# 已废弃：TXT 编辑链路

这些文件是"部署工具页（TXT 协议）"的实现，**不再参与构建**。

原因：部署工具的 TXT 协议链路已废弃，只保留 JSON v2。
对应功能现由 `src/tool/json_editor_page.cpp` 提供 —— 它直接承载工具的
`JsonEditorWidget`（原码），画布是 `tool_shim` 里的 `RvizEmbedWidget` 替身。

保留此目录仅作历史参考，不要重新加入 CMake。
