# samples —— 样例数据

仓库内可直接打开的数据，供手工验收与冒烟测试使用。全部为静态样例，不含任何
运行期状态。

| 目录 | 内容 | 用途 |
|---|---|---|
| `maps/floor1/` | JSON v2 单层地图六个文件（`meta`/`nodes`/`edges`/`bindings`/`zones`/`landmarks`） | 最小完整地图，验证「导入地图」与图元渲染 |
| `maps/load/` | 较大的一层地图（约 4 万站点的 JSON） | 验证大图加载、适应视图与性能观感 |
| `pointclouds/floor1.pcd` | 单层点云（约 49 MB，ASCII/binary 视原始文件而定） | 验证点云导入、抽稀与高度着色 |
| `pointclouds/floor10.pcd` | 较小点云 | 快速验证 |
| `models/forklift-01.stl` | 车体模型 | 验证车体 STL 渲染 |
| `screenshots/` | 部署工具页界面截图 | 文档配图来源 |

## 怎么用

「部署工具」页 → 左侧「地图」组「导入地图」→ 选择 `samples/maps/floor1`。
点云与模型分别在「导入点云」与「配置 → 车体配置 / 模型」里选。

## 与包内样例的区别

`src/forklift_nav_deploy/maps/load` 是**工具自带的 TXT 样例**（工具旧格式，
用于 TXT 装载链路的回归）；`src/forklift_nav_deploy/schema/schema_v2` 是
**JSON v2 的 schema 与样例**（`converted/` 为 CMake 测试读取的样例地图）。

`samples/` 是本仓库的「演示数据」入口，两者用途不同，不要互相替换。
