# ant_ui 源码包（Windows 10/11 x64）

这个包用于**在 Windows 上编译** ant_ui：QtCreator + Qt 5.12.8 `mingw73_64`。
只想运行、不想编译时，请用运行时发布包（`ant_ui-win-x64-*.zip`）。

## 三步上手

1. 安装 Qt 5.12.8 时勾选 `MinGW 7.3.0 64-bit`（安装器显示
   `Desktop Qt 5.12.8 MinGW 64-bit`）与 `Developer and Designer Tools → MinGW 7.3.0 64-bit`。
2. QtCreator 打开 `ant_ui\CMakeLists.txt`（或 `ant_ui\ant_ui.pro`），
   Kit 选 **Desktop Qt 5.12.8 MinGW 64-bit**，构建。
3. 运行。或者双击脚本走命令行：

   ```bat
   ant_ui\build_win_cmake.bat
   ant_ui\build_win_qmake.bat
   ```

## 目录

```
ant_ui\                程序源码（含 CMakeLists.txt、ant_ui.pro、third_party）
forklift_nav_deploy\   部署工具源码（编译进「部署工具」页，保持兄弟目录）
```

`forklift_nav_deploy` 不能挪走，否则「部署工具」页会被跳过（主壳仍可编译）。

## 已随包提供（离线可用，x64）

| 目录 | 内容 |
|---|---|
| `ant_ui\third_party\hp-socket` | HP-Socket 6.0.9 C API：头文件 + `HPSocket4C.lib` + `HPSocket4C.dll` |
| `ant_ui\third_party\yaml-cpp` | yaml-cpp 0.6.3 头文件 + `libyaml-cpp.a` |
| `ant_ui\third_party\libyaml` | `yaml.h` + `libyaml.a` |
| `ant_ui\third_party\pcd2grid` | pcd2grid 0.1.0 源码（点云地面过滤 + XY 栅格，编入 ant_ui；GPL-2.0-only） |

版本、ABI 与重新生成方法见 `ant_ui\third_party\README.md`；pcd2grid 的来源与
GPL 分发注意见 `ant_ui\third_party\pcd2grid\VENDORED.md`。

## 注意

- 只支持 **Windows 10 / 11 x64**；不支持 32 位与 Windows 7/8。
- 路径尽量纯 ASCII、不含空格（如 `D:\work\ant_ui-win-src`）。
- 分发给别人时要 `windeployqt --compiler-runtime`，否则缺 Qt/MinGW 运行库。
- 完整说明与排错见 `ant_ui\docs\QtCreator-Windows构建.md`。
