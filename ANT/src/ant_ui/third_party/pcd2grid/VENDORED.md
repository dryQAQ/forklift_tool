# pcd2grid（随源码编入的第三方库）

本目录是开源项目 **pcd2grid** 的 C++ 核心库副本，用于把 PCD/内存点云转换成
XY 俯视障碍栅格（PNG）与坐标/参数 JSON。

## 来源

- 上游目录：`D:\ui\03\ANT\pcd_to_png_portable\pcd_to_png_portable\cpp`
  （2026-12-08 已按此目录重新覆盖复制；`UPSTREAM_SHA256.txt` 记录每个文件的校验和）
- 上游版本：`0.1.0`（见原 `CMakeLists.txt` 的 `project(pcd2grid VERSION 0.1.0)`）
- 复制范围：`include/pcd2grid/**`、`src/**`、`LICENSE`、`README.md`
- 未复制：`cli/`、`tests/`、`examples/`、`CMakeLists.txt`、`pcd2grid.pri`
  （ant_ui 只需要核心库；验证由 `src/ant_ui/test/qmake/point_cloud_grid_export_smoke.pro`
  和 `ant_ui_point_cloud_grid_test` 完成）
- Python 参考实现 `pcd_to_png.py` / `dimian.py` 不编入 ant_ui：C++ 库就是同一算法的
  移植，运行时不需要 Python/NumPy/SciPy/Pillow。
- 本地修改：**无**。上游 `src/`、`include/` 文件保持原样。
- `README.md` 是上游说明，其中指向 `../pcd_to_png.py`、`../dimian.py` 的链接在副本中
  不可用，仅作算法/参数参考。

## 许可证

`pcd2grid` 使用 **GPL-2.0-only**（见同目录 `LICENSE`，每个源文件带
`SPDX-License-Identifier: GPL-2.0-only`）。

ant_ui 自身是 MIT；把本库静态编入 `ant_ui.exe` 后，**对外分发的可执行文件整体
受 GPL-2.0 约束**（需按 GPL 提供对应源码等）。如果该许可后果不可接受，不要编入
本目录的源码，改为替换实现或与上游确认重新授权。

## 构建方式

ant_ui 不把本目录作为 CMake 子工程，也不使用上游 `pcd2grid.pri`：

- CMake：`src/ant_ui/CMakeLists.txt` 定义 `ant_ui_pcd2grid` 静态库，直接编译
  `src/*.cpp`，`PUBLIC` 暴露本目录的 `include/`。
- qmake：`src/ant_ui/ant_ui.pro` 直接列出 7 个 `.cpp` 并加入 `include/` 的
  `INCLUDEPATH`（避开上游 `.pri` 里的 `CONFIG += c++14` 与项目 c++17 冲突）。

Qt 适配层是 header-only：`include/pcd2grid/qt/QtAdapter.h`。

## 升级方法

用上游新的 `include/`、`src/` 覆盖本目录同名内容，保留本文件与 `LICENSE`，
然后重新构建 ant_ui 并跑点云栅格冒烟测试。上游接口若有变化，先检查
`ant_ui/view/point_cloud_grid_export.cpp` 用到的
`convertPoints` / `toQImage` / `metadataToJson`。
