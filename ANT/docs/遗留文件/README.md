# 遗留文件

这里存放**本项目已经用不上、但按「可追溯」原则不删除**的文件。归档判据见
[../目录规范.md §5.1](../目录规范.md#51-遗留文件归档docs遗留文件)，三条同时满足才收进来：

1. 不属于任何构建输入（不在 `CMakeLists.txt` / `*.pro` / `*.pri` / `*.qrc` / `*.rc` 里）；
2. 不被任何源码 `#include`，也不被脚本或构建流程调用；
3. 已有替代实现，或功能已停止且结论已写入文档。

**这些文件不参与构建、不被引用。** 若将来要恢复，按下面「原路径」放回并补回构建清单即可。

## 对照表

### 1. `HPSocket源码片段/`（原 `src/ant_ui/src/`）

| 文件 | 说明 |
|---|---|
| `HPSocket.cpp`（23 KB） | HP-Socket 上游实现片段 |
| `HPSocket4C.cpp`（209 KB） | 同上（C API 部分） |

归档理由：两个文件都**不被任何构建编译**——`ant_ui.pro` 用 `SOURCES -=` 显式排除，
`CMakeLists.txt` 从未列入。它们缺少 `stdafx.h`、`TcpServer.h` 等上游内部头，单独编译
必然失败；且项目是**动态链接** `third_party/hp-socket` 的 `HPSocket4C.lib/.dll`，再编
这两份实现会与导入库重复定义。原文件内的 `#include "../Include/HPSocket/HPSocket.h"`
是上游原始相对路径，在本仓库中一直指向不存在的目录。

需要查上游实现细节时，请直接看 HP-Socket 官方 SDK 或
[../../docs/HP-Socket网络通信框架开发指南.pdf](../../docs/HP-Socket网络通信框架开发指南.pdf)。

### 2. `旧TXT编辑器/`（原 `src/ant_ui/deprecated/txt_editor/`）

| 文件 | 说明 |
|---|---|
| `deploy_tool_page.cpp` / `.h`（43 KB / 8.7 KB） | 旧的「部署工具」页宿主，走 TXT 地图链路 |
| `map_data_markers.cpp` / `.h` | 旧 TXT 地图数据 → Marker 的转换 |
| `README.md` | 当时的说明（自述「不参与构建，仅留档」） |

归档理由：工具的 **TXT 编辑链路已废弃**，现有「部署工具」页只保留 JSON v2
（`src/ant_ui/src/tool/json_editor_page.cpp`）。这套实现早已不在任何构建清单里。

### 3. `旧图标/`（原 `src/ant_ui/resources/`）

| 文件 | 说明 |
|---|---|
| `logo0.ico`（22 KB） | 旧版窗体图标候选 |
| `logo3.ico`（5.2 KB） | 旧版窗体图标候选 |
| `icons/logo0.ico`、`icons/logo3.ico` | 与上面两个**字节完全相同**（同哈希），是当初在两处各放了一份 |

归档理由：`ant_ui.qrc`、`resources/ant_ui.rc` 与全部源码都**零引用**；当前生效的是
`resources/logo.ico`（编进 exe 的窗体图标）与 `resources/logo.png`（`:/logo.png` 兜底）。

### 4. `一次性探针/`（原 `src/ant_ui/tools/probe/`）

| 文件 | 说明 |
|---|---|
| `auto_probe/auto_probe.pro`、`main.cpp` | 自动探测网关 v1/v2 能力的自检程序 |
| `v2_gateway_probe/probe.pro`、`main.cpp`（8.8 KB） | 本地模拟 v1 / v2 / 掉线 / 端口无人监听四种网关 |
| `ico_render.py`、`ico_struct.py`、`window_icon_probe.py` | 一次性图标审计脚本（把 ICO 各档位放大成对照图、校验 ICO 结构、抓窗口图标） |

归档理由：没有任何构建入口、没有脚本调用它们；三个 `.py` 的输出目录
（`probe/ico_preview`）早已不存在，脚本直接跑会在当前目录新建该目录。探针当初是为了
定位「v2 探测回退」问题，**结论已经写进**
[../../src/ant_ui/docs/同端口三连接16字节方案.md](../../src/ant_ui/docs/同端口三连接16字节方案.md)
（该文 3 处路径已改指本目录）。

> ⚠ 恢复注意：两个 `.pro` 用的是相对包根的路径（`$$PWD/../../..`），归档后层级变深，
> 需要按新的层级修正 `INCLUDEPATH` / `SOURCES` 才能编译。

### 5. `手工验收程序/`（原 `src/ant_ui/test/manual/`）

| 文件 | 说明 |
|---|---|
| `verify_vehicle_file_browser.cpp`（7.2 KB） | 单独起一个窗口验收「车体文件浏览器」对话框 |
| `probe_ifaces.cpp` | 打印本机网络接口，排查网关绑定地址 |
| `run_tool1_test.ps1` | 跑工具1调试台测试并收集输出的批处理 |

归档理由：零引用、无构建入口（CMake 与 qmake 都没有它们）。对应的行为已有自动用例
覆盖——车体文件浏览走 `test/gui/json_editor_page_test.cpp`，协议/流水线走
`test/unit/`；网络接口信息可用 `ipconfig` 直接看。

## 恢复一个文件的最小步骤

```powershell
# 例：恢复旧 TXT 编辑器
Move-Item docs\遗留文件\旧TXT编辑器\* src\ant_ui\deprecated\txt_editor\
# 然后在 src\ant_ui\CMakeLists.txt 与 ant_ui.pro 里补回对应源文件条目
# 并跑一遍 scripts\check-sources.ps1 确认清单完整
```

## 不在这里的东西

- `src/ant_ui/test/qmake/`：**保留在源码树**。它是没有 CMake 的机器上跑单条测试的
  入口，与 CMake 目标一一对应，用法写在仓库 README；
- `samples/`：演示数据，不是遗留物；
- `src/ant_ui/docs/通信协议方案讨论.md`：虽已被《协议v1规范》取代，但被 4 处引用，
  属于决策追溯证据，留在文档目录。
