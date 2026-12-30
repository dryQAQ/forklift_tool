# 顶部「保存」按钮（2026-11-18）

## 改动

在编辑页顶部栏（`EditorProtocolHost` 的 `protocolHeader`）左上角新增 **保存** 按钮：

```
[保存] TXT 旧版地图编辑                    快速添加站点  避障范围显示  点云来源 [自动]  [切换到 JSON]
```

位置：协议标题右侧、`切换到 TXT/JSON` 按钮左侧（标题左侧即整个工具窗口左上角区域）。

## 实现

- `src/ui/editor_protocol_host.cpp`
  - 新增 `saveButton_`（objectName `protocolSave`），插在 `protocolLabel_` 之后、`addStretch()` 之前，
    因此无论切到哪个协议都固定在最左。
  - 新增样式 `#protocolSave`：绿色主操作按钮，含 hover / pressed / disabled 状态。
  - 新增槽 `EditorProtocolHost::onSaveClicked()` → `savePage(activeProtocol_)`，
    与 `Ctrl+S` 走**完全相同的保存流程**（含校验、失败提示、重入守卫、成功后刷新主界面快照）。
- `include/forklift_nav_deploy/ui/editor_protocol_host.h`：新增 `saveButton_` 成员与槽声明。

保存入口复用 `savePage()`，因此：

- TXT 页：先 `tar` 打包备份（超时 10s）再写 11 个 txt，成功后非阻塞提示；
- JSON 页：六文件事务式保存，未修改时跳过落盘；
- 保存进行中再次点击按钮会被重入守卫忽略并记日志，不会叠加对话框。

## 验证

用真实 `EditorProtocolHost`（链接实际静态库与 app 对象）离屏渲染顶部栏，抓取 header 截图并断言几何位置：

| 协议 | 保存按钮 x | 切换按钮 x | 结果 |
| --- | --- | --- | --- |
| TXT | 151（宽 60） | 1157 | PASS：位于切换按钮左侧、左上角区域 |
| JSON | 213（宽 60） | 1167 | PASS：位于切换按钮左侧、左上角区域 |

截图见 `docs/save_button_ui_2026-11-18/header_txt.png`、`header_json.png`。

`catkin_make --pkg forklift_nav_deploy` 编译通过。
