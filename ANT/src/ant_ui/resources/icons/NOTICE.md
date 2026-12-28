# Toolbar icon assets

`fa-*.svg` are unmodified shape paths from **Font Awesome Free 6.5.2**,
solid style, recolored to white (`fill="#FFFFFF"`) for the dark toolbar.

- Source: <https://fontawesome.com>
- License: <https://fontawesome.com/license/free>
- Icons: CC BY 4.0; Fonts: SIL OFL 1.1; Code: MIT License
- Copyright 2024 Fonticons, Inc.

Keep this notice with the assets when redistributing.

## Message-bar icons

`ant-message-*.svg`（info / success / error / warning）复制自参考工程
`QtAntWidgets` 的 AntMessage 组件资源（`resources/Imgs/`），
用于主窗口底部、状态栏上方的状态消息条。改动颜色/图形时请同步
`src/ant_ui/src/ui/ant_message.cpp` 的类型图标路径。

## Connection badge icons

`vehicle-link-off.svg` / `vehicle-link-on.svg` 是部署工具页**画布左上角的连接状态角标**，
形状路径同样来自 **Font Awesome Free 6.5.2** solid 风格（除 `fill` 改色外未改动图形）：

- `vehicle-link-off.svg` = solid `plug-circle-xmark`，改色 `#D32F2F`；
  未连接车体时显示红色插头图标 + 文字「未连接车体 · 当前本机文件」；
- `vehicle-link-on.svg` = solid `plug-circle-check`，改色 `#2E7D32`；
  已连接时显示绿色图标 + 文字「已连接 host:port」。

角标文字字号由 `display.canvas_hint_font_size`（默认 20）决定并加粗。

许可与上面的 `fa-*.svg` 相同（Icons: CC BY 4.0），保留本 NOTICE 一起分发。

## Checkbox check mark

`check-white.svg` 是路线页「路线属性」蓝色勾选框上的白色对勾，由本项目直接绘制
（16×16 viewBox，无第三方图形），不依赖 QtSvg 之外的许可；改颜色/线宽时同步
`src/ant_ui/src/tool/route_property_panel.cpp` 的 `QCheckBox::indicator` 样式。

