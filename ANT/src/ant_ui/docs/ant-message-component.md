# AntMessage 状态消息条（主窗口底部）：本地集成与依赖管理

> 适用代码：`ant_ui` 主窗口底部的旧式瞬态消息条。
> **状态消息弹窗默认全部隐藏，唯一例外是保存成功且显示保存位置**：
> `MainWindow::showStatusMessage` 通过 `ui::isSaveLocationStatusPopupText` 只让
> 「已保存：…」「已保存地图压缩包：…」「已保存到车体 …」「已写回车体 …」「已另存为：…」
> 等保存成功位置提示创建、显示并按 FIFO 排队 `ui::StatusMessagePopup`；导入、点云图显示、
> 导出、连接、进度、失败/取消、设置已保存（无位置）等其它状态消息均不弹窗、不入队，
> 调用方原有的日志、状态栏与业务命令保持不变。
> 当前版本主窗口已统一隐藏底部瞬态状态消息条（`MainWindow::showTransientStatusMessage`
> 不展示任何消息，包括车体活动错误码、连接/自动加载状态与控制反馈）；本组件的源码与
> 独立冒烟测试保留，供后续按需恢复或复用（最多 3 条、去重、默认 4 s 自动消失）。
> 参考工程 QtAntWidgets 的 `AntMessage` / `AntMessageManager`（仅开发期对照，
> 不进入本仓构建输入）。本文说明本地文件、与参考实现的差异、依赖方向和升级方式。

## 1. 结论

- 消息条**源码、图标、测试全部在本仓**，构建与运行不读取仓库外的参考工程；
- `CMakeLists.txt`、`ant_ui.pro`、`ant_ui.qrc` 只引用本仓相对路径；
- 参考工程只在开发期用于对照，**不是** git submodule、不是外部 SDK、不是运行期路径；
- 图标是唯一的“复制文件”：4 个 SVG 从参考组件复制到
  `resources/icons/ant-message-*.svg`，来源与许可说明见
  [resources/icons/NOTICE.md](../resources/icons/NOTICE.md)。

## 2. 本地文件清单

| 文件 | 职责 |
|---|---|
| [include/ant_ui/ui/status_message_popup.h](../include/ant_ui/ui/status_message_popup.h)<br>[src/ui/status_message_popup.cpp](../src/ui/status_message_popup.cpp) | 保存成功位置弹窗（非模态系统窗体 + 标准「确定」按钮，不自动消失）；MainWindow 仅对保存成功且带保存位置的消息创建/排队，其余状态消息不弹窗、不入队 |
| [include/ant_ui/ui/ant_message.h](../include/ant_ui/ui/ant_message.h) | 旧式单条消息：类型枚举、绘制、图标、计时、透明度动画属性（主窗口当前不展示） |
| [src/ui/ant_message.cpp](../src/ui/ant_message.cpp) | 白底圆角 + 类型图标 + 阴影 + 省略文本；颜色常量内联，不依赖 DesignSystem |
| [include/ant_ui/ui/ant_message_manager.h](../include/ant_ui/ui/ant_message_manager.h) | 主窗口底部消息队列：锚定控件、宿主控件、最多 3 条、去重、进出场、底部边距提供者 |
| [src/ui/ant_message_manager.cpp](../src/ui/ant_message_manager.cpp) | 定位/堆叠/超时/动画/窗口 resize 重新居中 |
| [resources/icons/ant-message-info.svg](../resources/icons/ant-message-info.svg) 等 4 个 | 类型图标（info / success / error / warning） |
| [test/qmake/ant_message_smoke.cpp](../test/qmake/ant_message_smoke.cpp)<br>[test/qmake/ant_message_smoke.pro](../test/qmake/ant_message_smoke.pro) | 不依赖 GTest/CMake 的布局与生命周期冒烟 |
| `ant_ui.pro` / `CMakeLists.txt` | 显式源清单（主目标；`ant_ui_json_page_test` 也可复用同一实现） |
| `ant_ui.qrc` | `/icons/ant-message-*.svg` 资源别名 |

调用链（只向下依赖，不反向）：

```
MainWindow（app 组合根）
  ├─ ui::StatusMessagePopup（仅保存成功且带保存位置的状态消息：筛选器放行后排队显示）
  └─ ui::AntMessageManager（旧式瞬态消息组件，主窗口当前不再送入消息）
       └─ ui::AntMessage
            └─ QIcon(":/icons/ant-message-*.svg")
```

- 消息条由**主窗口**持有，所有模块页通用；位置 = 主窗口底部居中、
  底部状态栏上方（`setBottomMarginProvider` 返回 `statusBar()->height() + 12`）；
- `ui/ant_message*` 不 include `tool/`、不 include 工具源码，也不依赖仓库外的参考工程目录；
- 图标从 qrc 读取，构建期由 rcc 打进 exe，运行期不需要外部资源目录。

## 3. 与参考组件的对照

| 参考组件文件/能力 | 本地落点 | 本地化改动 |
|---|---|---|
| `AntMessage.h/.cpp` | `ui/ant_message.{h,cpp}` | 去掉 DesignSystem/MaskWidget/TransparentMask；颜色内联为参考浅色主题；消息文本单行省略；鼠标事件穿透 |
| `AntMessageManager.h/.cpp` | `ui/ant_message_manager.{h,cpp}` | 全局单例改为“锚定 target + 宿主 host”实例；顶部居中改为**主窗口底部、状态栏上方居中**；最多 3 条；同文案续期；窗口 resize 重新布局；`setBottomMarginProvider` 把状态栏高度计入底边距 |
| `resources/Imgs/info.svg`、`true.svg`、`error.svg`、`warning.svg` | `resources/icons/ant-message-{info,success,error,warning}.svg` | 原样复制（文件字节不变），改语义文件名 |
| `QSvgRenderer`（QtSvg 模块） | `QIcon` + 现有 `imageformats/qsvg.dll` | 不新增 QtSvg 链接依赖；缺插件时画类型色圆点兜底 |
| `DesignSystem` 的 `msgBgColor` / `msgTextColor` | `ant_message.cpp` 的 `kBackgroundColor` / `kTextColor` | 浅色主题常量：白底、`#1E1E1E` 文字 |

**没有复制**未使用的 `DesignSystem`、`MaskWidget`、`TransparentMask`、`StyleSheet`、
`AntResources.qrc` 整包或参考预览图；避免把整个上游目录带进来形成第二套基础设施。

## 4. 目录依赖管理规则

1. 组件源码放在 `include/ant_ui/ui/` 与 `src/ui/`，遵循接口/实现分离；
2. 图标只放 `resources/icons/`，由 `ant_ui.qrc` 单点登记；
3. 构建清单只写本仓相对路径（`$$PWD` / `${CMAKE_CURRENT_SOURCE_DIR}`），
   不写 `D:\`、`C:\` 等仓库外绝对路径；
4. 新增/替换外部组件时，先判断是否真的需要整包：
   - 只复制**实际使用**的文件；
   - 代码按职责落到现有模块，不新建平行基础设施；
   - 保留来源/许可说明（组件文档 + `resources/icons/NOTICE.md`）；
   - 在 `ant_ui.pro` 与 `CMakeLists.txt` 两份清单同步登记；
   - 补一条可独立运行的测试或冒烟入口。

`scripts/check-sources.ps1` 新增“构建/资源清单不引用仓库外绝对路径”检查，
防止后续把参考工程路径写回构建文件。

## 5. 升级/替换参考组件时

1. 对照参考组件的新版本，只把实际使用的差异移植到上述本地文件；
2. 不添加对参考工程目录的 include、submodule、环境变量或构建路径；
3. 若新增图标：复制到 `resources/icons/`、更新 `ant_ui.qrc` 与 `NOTICE.md`；
4. 若新增源文件：同步 `ant_ui.pro`、`CMakeLists.txt`（主目标）和本清单；
5. 跑冒烟：

```powershell
cd src\ant_ui\test\qmake
qmake ant_message_smoke.pro CONFIG+=release
mingw32-make -f Makefile.Release
set QT_QPA_PLATFORM=offscreen
release\ant_message_smoke.exe [截图.png]
```

期望输出 `ant_message_smoke: OK`，退出码 0。

保存成功位置弹窗的独立冒烟：

```powershell
qmake status_message_popup_smoke.pro CONFIG+=release
mingw32-make -f Makefile.Release
set QT_QPA_PLATFORM=offscreen
release\status_message_popup_smoke.exe [截图.png]
```

期望输出 `status_message_popup_smoke: OK`，退出码 0；验证系统窗体样式、不自动消失、
必须点「确定」、非模态与不抢焦点，以及筛选器只放行保存成功且带保存位置的消息。

## 6. 快速审计

```powershell
# 1) 构建清单不应出现仓库外绝对路径
Select-String -Path src\ant_ui\CMakeLists.txt,src\ant_ui\ant_ui.pro,src\ant_ui\ant_ui.qrc `
  -Pattern '[A-Za-z]:[\\/]'

# 2) 静态校验（含清单路径存在性、include 解析、外部绝对路径、断链）
powershell -ExecutionPolicy Bypass -File scripts\check-sources.ps1
```

参考工程只作为开发期对照；上面的审计通过即表示交付物不依赖它。
