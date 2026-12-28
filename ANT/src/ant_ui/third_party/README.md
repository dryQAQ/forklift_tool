# third_party —— 随包第三方依赖

本目录让**源码包解压后即可用 QtCreator 编译**，无需现场下载第三方库。

| 目录 | 内容 | 版本 | 许可证 |
|---|---|---|---|
| `hp-socket/` | HP-Socket C API（头文件 + `HPSocket4C.lib` + `HPSocket4C.dll`） | 6.0.9（TCP/UDP） | Apache-2.0 |
| `yaml-cpp/` | `include/yaml-cpp/**` + `lib/libyaml-cpp.a` | 0.6.3 | MIT |
| `libyaml/` | `include/yaml.h` + `lib/libyaml.a` | 0.2.x | MIT |
| `pcd2grid/` | 点云地面过滤 + XY 栅格 C++ 源码（`include/pcd2grid/**` + `src/**`） | 0.1.0 | **GPL-2.0-only** |

前三个目录为 **x86_64 预编译产物**，仅用于 **Windows 10/11 x64** 的 MinGW 构建；
Linux 构建请使用系统包（`libhpsocket4c-dev`、`libyaml-cpp-dev`、`libyaml-dev`），
CMake 只在 `WIN32 AND MINGW` 时把本目录作为默认值。

`pcd2grid/` 是**随源码编入**的纯 C++ 库（没有预编译 `.a/.lib`），CMake 编译为
`ant_ui_pcd2grid` 静态库、qmake 直接编入 `ant_ui`；详见
[pcd2grid/VENDORED.md](pcd2grid/VENDORED.md)。它与 ant_ui 的 MIT 许可证不同：
**把该库编入 `ant_ui.exe` 后，对外分发的可执行文件整体受 GPL-2.0 约束**；
若不能接受，请移除该库或替换实现。

## 版本与 ABI

- Qt：5.12.8 `mingw73_64`（Qt 安装器里的 `Desktop Qt 5.12.8 MinGW 64-bit`），
  编译器是 MinGW-w64 **GCC 7.3.0**（`x86_64-posix-seh`）。
- **C++ 静态库必须用链接它时的同一个 libstdc++ 编译**：
  - `yaml-cpp/lib/libyaml-cpp.a` 由 **GCC 7.3.0** 编译（与 Qt kit 相同），
    与 ant_ui 的编译单元共用一套 `std::__cxx11::basic_string` 等符号。
  - 反面案例（实际踩过）：GCC 9.x 编出的 `libyaml-cpp.a` 会调用
    `std::__cxx11::basic_stringstream<char>::basic_stringstream()`（无参构造），
    而 GCC 7.3 的 `libstdc++.a` 只导出 `basic_stringstream(ios_base::openmode)`
    这一个重载，链接期直接报：

    ```
    libyaml-cpp.a(exp.cpp.obj): undefined reference to
    `std::__cxx11::basic_stringstream<char, std::char_traits<char>,
     std::allocator<char> >::basic_stringstream()'
    ```

    注意「GCC 5 以后 ABI 稳定」并不能覆盖这种情况：ABI 稳定说的是
    `std::string` 的布局和修饰名，而标准库有些成员函数在版本之间
    在「头文件内联」和「库内显式实例化」之间搬过家。
  - `libyaml/lib/libyaml.a` 是**纯 C** 库（成员是 `api.c.obj` 这类），
    不依赖 libstdc++，随包仍是 GCC 9.3 编译，可直接链接。
- `HPSocket4C.lib` 是 COFF 导入库，MinGW 可直接链接；运行时需要 `bin/HPSocket4C.dll`。

## 链接失败时怎么办

| 现象 | 处理 |
|---|---|
| `undefined reference to std::__cxx11::...` | yaml 库与编译器 ABI 不匹配：用 `ant_ui\build_win_yaml_cpp.bat` 以 kit 的 GCC 7.3 重编（见下） |
| `cannot find -lHPSocket4C` | 路径含空格或中文字符，或 `HPSOCKET_ROOT` 指错；改用纯 ASCII 路径 |
| 运行时报缺少 `HPSocket4C.dll` | 把 `third_party/hp-socket/bin/HPSocket4C.dll` 拷到 exe 同目录，或用 `windeployqt` 后手动补 |

## 重新生成 yaml 库（兜底）

`libyaml-cpp.a` 必须用 Qt kit 里的 GCC 7.3 编译。最省事的是随包脚本，
不需要安装 CMake：

```bat
:: Windows 上执行；默认下载 0.6.3 到 build-yaml-cpp\ 再编译
ant_ui\build_win_yaml_cpp.bat

:: 或者用已经解压好的源码树
ant_ui\build_win_yaml_cpp.bat D:\src\yaml-cpp-0.6.3
```

脚本用 `%MINGWDIR%\bin\g++.exe` 逐个编译 `src\*.cpp`
（`-O2 -std=c++11 -DNDEBUG -I include`），`ar rcs` 打包后覆盖到
`third_party/yaml-cpp/lib/`，旧库备份到 `build-yaml-cpp\libyaml-cpp.a.bak`。
`MINGWDIR` 默认 `C:\Qt\Tools\mingw730_64`，可用环境变量覆盖。

两个坑：

- 编译时 `%MINGWDIR%\bin` 必须在 `PATH` 上。否则 `cc1plus.exe` 找不到自己的
  DLL（`libisl`/`libmpc` 等在工具链 bin 里），会**静默退出**：退出码 1、
  没有任何错误输出，看起来像「什么都没发生」。
- 不要用比 7.3 新的 MinGW 编这个库。想用 CMake 也可以，但生成器必须指向同一个
  `g++.exe`：

```bat
cmake -S yaml-cpp-0.6.3 -B build-yamlcpp -G "MinGW Makefiles" ^
      -DCMAKE_BUILD_TYPE=Release -DYAML_CPP_BUILD_TESTS=OFF -DYAML_CPP_BUILD_TOOLS=OFF ^
      -DCMAKE_CXX_COMPILER=C:/Qt/Tools/mingw730_64/bin/g++.exe
cmake --build build-yamlcpp -j
```

`libyaml` 是 C 库，随包产物可直接用；要重编时任意 MinGW/CMake 都行，
把 `libyaml.a` 覆盖到 `third_party/libyaml/lib/` 即可，头文件无需改动。

替换 `.a` 之后重新构建就会自动重链：`ant_ui.pro` 里已经把这三个库加进
`PRE_TARGETDEPS`（CMake 用 `find_library` 拿到绝对路径链接，本身就带依赖）。
如果用的是本次改动之前生成的 Makefile，先执行一次 qmake 让它重新生成——
否则 QtCreator 只会报 `Nothing to be done for 'first'`，可执行文件还是旧的。

## 升级 HP-Socket

替换 `hp-socket/include/hpsocket/`、`hp-socket/lib/HPSocket4C.lib`、
`hp-socket/bin/HPSocket4C.dll` 三处，保持目录名不变。
`ant_ui` 只用 C API（`<hpsocket/HPSocket4C.h>`），不需要 C++ 版 `HPSocket.lib`。
