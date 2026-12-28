# pcd2grid — PCD 地面过滤与 XY 栅格 C++ 库

面向 **C++14 / Qt 5.12.8 / MinGW64** 的可复用库。把 PCD 点云转换为 XY 俯视
障碍栅格，输出 `QImage`（PNG）以及坐标/分辨率 JSON；核心库不依赖 Qt，Qt 适配层
是 header-only。

算法与仓库根目录的 Python 工具 [../pcd_to_png.py](../pcd_to_png.py)、
[../dimian.py](../dimian.py) 对应：渐进形态学滤波（PMF）去地面、相对地面高度
过滤、XY 栅格化。Python 版本保留为参考实现和测试基线。

## 特性

- PCD 读取：ASCII、binary、binary_compressed（内置 PCL 单块 LZF 解压，不依赖 PCL/Open3D）。
- 地面过滤：PMF 或固定地面高度。
- 过滤：`maxHeight`（相对局部地面）和 `maxZ`（绝对高度）。
- 栅格化：分辨率、留白、`minPoints`、`maxCells` 内存保护。
- 输出：`GridMap` 原始像素、完整元数据、`QImage`、PNG/JSON/非地面 PCD。
- 核心无 Qt 依赖；Qt 适配层支持 `QString`/`QFile`，解决 Windows 中文路径。
- CMake 和 qmake 两种集成方式；无 PCL、OpenCV、Boost 依赖。
- C++14，不依赖 `std::filesystem`、`std::optional`，兼容 Qt 5.12.8 自带 MinGW 7.3。

## 目录

```text
cpp/
├── include/pcd2grid/       公共头文件
│   └── qt/QtAdapter.h      header-only Qt 适配层
├── src/                    核心实现
├── cli/main.cpp            可选命令行工具
├── examples/               集成示例和 qmake demo
├── tests/                  C++ 测试和固定数据
├── tools/generate_fixtures.py
├── pcd2grid.pri            qmake 集成文件
└── CMakeLists.txt
```

## 依赖

- C++14 编译器。目标环境：Qt 5.12.8 自带 MinGW 7.3 64-bit，或兼容的 GCC/Clang/MSVC。
- Qt 5.12+ 的 `QtCore`、`QtGui`：仅使用 Qt 适配层或 CLI 时需要。
- 核心库本身只需要 C++ 标准库。

## 构建（CMake + MinGW64 + Qt 5.12.8）

把 Qt 的 MinGW 工具链和 Qt 库路径替换成实际安装位置：

```bat
set PATH=C:\Qt\Qt5.12.8\Tools\mingw730_64\bin;%PATH%
cmake -S cpp -B cpp\build -G "MinGW Makefiles" ^
  -DCMAKE_PREFIX_PATH=C:/Qt/Qt5.12.8/5.12.8/mingw73_64 ^
  -DPCD2GRID_BUILD_QT=ON ^
  -DPCD2GRID_BUILD_CLI=ON ^
  -DPCD2GRID_BUILD_TESTS=ON
cmake --build cpp\build -j
cd cpp\build
ctest --output-on-failure
```

CMake 选项：

| 选项 | 默认 | 说明 |
| --- | --- | --- |
| `PCD2GRID_BUILD_QT` | `ON` | 查找 Qt5，生成 `pcd2grid::qt` 和可选 CLI |
| `PCD2GRID_BUILD_CLI` | `OFF` | 构建 `pcd2grid` 命令行工具 |
| `PCD2GRID_BUILD_TESTS` | 顶层工程 `ON` | 构建 CTest 测试 |
| `PCD2GRID_INSTALL` | 顶层工程 `ON` | 安装库、头文件和 CMake 配置 |

仅使用核心库、不装 Qt：

```bat
cmake -S cpp -B cpp\build-core -G "MinGW Makefiles" -DPCD2GRID_BUILD_QT=OFF
cmake --build cpp\build-core
```

> 本机验证环境为 WSL Ubuntu 20.04 + Qt 5.12.8 + GCC 9.4；MinGW 7.3 的最终编译
> 由 Qt Creator 工程确认。代码限制在 C++14 和 Qt 5.12 API。

## 集成到已有 Qt 工程

### CMake `add_subdirectory`

```cmake
set(PCD2GRID_BUILD_QT ON)
set(PCD2GRID_BUILD_CLI OFF)
set(PCD2GRID_BUILD_TESTS OFF)
add_subdirectory(third_party/pcd2grid/cpp)

target_link_libraries(MyApp PRIVATE pcd2grid::qt)
```

`pcd2grid::qt` 是接口 target，链接核心库和 `Qt5::Core`/`Qt5::Gui`；只需要核心
算法时链接 `pcd2grid::pcd2grid`，不要包含 QtAdapter.h。

### qmake

在 `.pro` 中：

```qmake
QT += core gui
CONFIG += c++14
include(C:/path/to/pcd2grid/cpp/pcd2grid.pri)
```

`pcd2grid.pri` 会加入核心源文件、头文件路径，并链接 Qt Core/Gui。示例见
`examples/pcd2grid_demo.pro`。

### 安装后 `find_package`

```bat
cmake --install cpp\build --prefix C:/libs/pcd2grid
```

```cmake
find_package(pcd2grid CONFIG REQUIRED)
target_link_libraries(MyApp PRIVATE pcd2grid::pcd2grid Qt5::Core Qt5::Gui)
```

安装导出只包含核心库；Qt 适配层是头文件，链接 Qt 后在项目中包含
`<pcd2grid/qt/QtAdapter.h>` 即可。

## API 快速开始

### 读取 PCD、转换、保存 PNG/JSON/非地面 PCD

```cpp
#include <pcd2grid/pcd2grid.h>
#include <pcd2grid/qt/QtAdapter.h>

pcd2grid::ConversionConfig config;
config.ground.method = pcd2grid::GroundMethod::Pmf;
config.ground.hasMaxHeight = true;
config.ground.maxHeight = 1.0;       // 只保留地面上方 (0.3, 1.0] m
config.raster.resolution = 0.05;     // 20 px/m

auto result = pcd2grid::qt::convertPcdFile(QStringLiteral("map.pcd"), config);

QString error;
if (!pcd2grid::qt::saveResult(
        result,
        QStringLiteral("output/map.png"),
        QStringLiteral("output/non_ground.pcd"),
        &error)) {
    // error 为中文错误说明
}
```

输出：

- `output/map.png`：8-bit 灰度；黑色 0 为障碍，白色 255 为背景。
- `output/map.json`：与 Python 工具相同 schema 的坐标/参数/统计信息。
- `output/non_ground.pcd`：可选，参与投影的 XYZ 点。

### 直接使用内存点云

```cpp
pcd2grid::PointCloud points;
points.push_back(pcd2grid::Point3{0.0, 0.0, 0.0});
points.push_back(pcd2grid::Point3{1.0, 1.0, 0.5});

pcd2grid::ConversionConfig config;
config.ground = pcd2grid::GroundFilterConfig::fixedHeight(-1.2);
auto result = pcd2grid::convertPoints(points, config);

const QImage image = pcd2grid::qt::toQImage(result.grid);
const std::vector<std::uint8_t>& pixels = result.grid.pixels;
const pcd2grid::Metadata& metadata = result.grid.metadata;
```

### 坐标换算

```cpp
int u = 0, v = 0;
result.grid.worldToPixel(1.2, 3.4, u, v);   // 像素单元索引

double x = 0.0, y = 0.0;
result.grid.pixelCenterToWorld(u, v, x, y); // 该像素中心的世界坐标
```

- 图片右方为 +X，上方为 +Y；像素 u 向右、v 向下，左上像素中心为 (0,0)。
- `worldToPixel` 使用 `u=floor((x-originX)/resolution)`、
  `v=height-1-floor((y-originY)/resolution)`。
- 不自动裁剪越界坐标；调用方可先用 `grid.contains(u,v)`。

### 低层接口

- `readPcd` / `readPcdFile` / `parsePcd`：读取点云。
- `removeGround(points, GroundFilterConfig, maxCells)`：只做地面/高度过滤，
  返回地面掩码、每点地面高度、保留点。
- `rasterize(obstacles, RasterConfig, boundsPoints)`：只做栅格化。
- `progressiveMorphologicalFilter(points, PmfParams, returnGroundHeight)`：直接调用 PMF。
- `metadataToJson(metadata)`：核心 JSON 序列化，不依赖 Qt。
- `writePcdBinary` / `writePcdBinaryFile`：XYZ 二进制 PCD。

## 参数

| `ConversionConfig` 字段 | CLI 参数 | 默认 | 说明 |
| --- | --- | --- | --- |
| `ground.method` | `--ground-method` | `Pmf` | `Pmf` 或 `Height` |
| `ground.groundZ` + `hasGroundZ` | `--ground-z` | 无 | 固定地面 Z；Height 模式必填 |
| `ground.threshold` | `--ground-threshold` | 0.3 | 地面上方此高度以内去除，米 |
| `ground.gridSize` | `--ground-grid` | 0.5 | PMF 格网边长，米 |
| `ground.maxWindow` | `--ground-window` | 33 | PMF 最大窗口，奇数且 ≥3 |
| `ground.slope` | `--ground-slope` | 0.15 | PMF 坡度容忍参数 |
| `ground.maxHeight` + `hasMaxHeight` | `--max-height` | 无 | 相对局部地面的高度上限 |
| `ground.maxZ` + `hasMaxZ` | `--max-z` | 无 | 绝对 Z 上限 |
| `raster.resolution` | `--resolution` | 0.05 | 米/像素 |
| `raster.padding` | `--padding` | 1.0 | 四周留白，米 |
| `raster.minPoints` | `--min-points` | 1 | 每像素至少多少点才判为障碍 |
| `raster.maxCells` | `--max-cells` | 20000000 | 地面格网/图片最大单元数 |

`hasGroundZ`、`hasMaxHeight`、`hasMaxZ` 显式表示“是否有值”；不要只赋值而忘记
置位。`GroundFilterConfig::fixedHeight(z)` 会同时设置 `method`、`groundZ` 和
`hasGroundZ`。

## 命令行工具

构建时加 `-DPCD2GRID_BUILD_CLI=ON`，生成 `pcd2grid`：

```bat
cpp\build\pcd2grid.exe cpp\tests\data\sample.pcd -o cpp\build\sample.png --max-height 1.0
```

参数与 Python 工具一致：

```text
pcd2grid <input.pcd> [-o output.png] [--resolution 0.05] [--padding 1.0]
         [--ground-method pmf|height] [--ground-z Z]
         [--ground-threshold 0.3] [--ground-grid 0.5]
         [--ground-window 33] [--ground-slope 0.15]
         [--max-height H] [--max-z Z] [--min-points 1]
         [--max-cells 20000000] [--save-non-ground path.pcd]
```

参数错误返回 2，数据/读写/转换错误返回 1，成功返回 0。

CLI 依赖 Qt5Core/Qt5Gui DLL；在 Qt 命令行环境中运行，或用 `windeployqt`
部署后再分发。

## 输出与元数据

`grid.pixels` 行优先，`0` 为障碍，`255` 为背景。`Metadata` 字段：

| 字段 | 含义 |
| --- | --- |
| `projection` | 投影说明 |
| `widthPx` / `heightPx` | 图片尺寸 |
| `resolutionMPerPixel` / `scalePixelsPerMeter` | 米/像素、像素/米 |
| `sizeM` | 图片物理尺寸 |
| `centerWorldXYM` | 图片几何中心的地图 XY |
| `centerPixelUV` | 图片中心连续像素坐标 |
| `originLowerLeftXYM` | 左下外边界地图坐标 |
| `boundsWorldXYM` | 地图范围 |
| `pixelCenterToWorldMatrix` / `worldToPixelCenterMatrix` | 3×3 齐次变换及逆 |
| `pixelConvention` / `pointToPixelFormula` | 坐标约定 |
| `occupiedPixels` | 障碍像素数 |
| `points` | input/valid/ground/projected 计数 |
| `filter` | 实际过滤参数 |
| `inputPcd` / `image` | 输入 PCD、输出图片名（由文件接口填写） |
| `schemaVersion` / `generatorName` / `generatorVersion` | schema 与版本 |

JSON 文本格式（空格、浮点打印位数）不要求与 Python 字节一致；解析后的数值和
键名一致。

## 算法说明

1. PCD 读取 XYZ，忽略 intensity 等附加字段。
2. PMF：格网最低点 → 空格最近邻填充 → 逐级灰度开运算（反射边界）→ 自适应
   高度阈值更新地面高度 → 每点分类。
3. 固定高度模式直接使用 `groundZ`。
4. `maxHeight`/`maxZ` 只对非地面点继续筛选。
5. 按分辨率将障碍点投影到 XY 栅格，`minPoints` 决定占用；`boundsPoints`（通常
   是全部有效点，包括地面）决定图片范围。
6. 生成 PNG 和坐标/参数 JSON。

PMF 在多层建筑、悬空平台、缺少地面回波等场景可能误判；请用实际 PCD 调整
`groundThreshold`、`groundGrid`、`groundSlope`、`maxHeight` 并检查结果。

### 与 Python 参考的已知差异

- 空格最近邻填充使用精确欧氏距离；等距时的源选择采用确定性的行列优先规则，
  可能与 SciPy `distance_transform_edt` 不同。距离相同，只有并列单元地面 z
  不同时 PMF 结果才可能不同。样例和常规稠密地图不受影响。
- Qt 写出的 PNG 编码字节、JSON 数字文本可能与 Pillow/Python 不同；像素值和
  元数据数值一致。
- C++ 解析器对畸形 ASCII PCD 比 `np.loadtxt` 更严格。
- 只实现 PCL 官方单块 LZF `binary_compressed`；不支持非标准逐字段压缩块。

## 测试

```bash
cd cpp/build
ctest --output-on-failure
```

或在 WSL 中：

```bash
cmake -S cpp -B cpp/build -DPCD2GRID_BUILD_QT=ON -DPCD2GRID_BUILD_CLI=ON -DPCD2GRID_BUILD_TESTS=ON
cmake --build cpp/build -j
cd cpp/build && ctest --output-on-failure
```

测试固定数据由 Python 参考实现生成，说明见 [tests/data/README.md](tests/data/README.md)；
重新生成使用 [tools/generate_fixtures.py](tools/generate_fixtures.py)。

## 许可证

本库是 Python 参考实现的 C++ 移植，沿用仓库根目录 [GPL-2.0](../LICENSE)；
每个源文件带 `SPDX-License-Identifier: GPL-2.0-only`。如果您的项目许可证与
GPL-2.0 不兼容，需要先确认是否有权重新授权。
