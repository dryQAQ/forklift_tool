#pragma once
#include <QLabel>
#include <QVariant>
#include "forklift_perception_console/console_status.h"
namespace forklift_perception_console {
// 固定几何灯态更新，重复颜色不重绘样式。 / Update fixed-size indicator, skipping unchanged colors.
inline void updateIndicatorLabel(QLabel* label, const IndicatorState& state) {
  if (label->property("lampColor").toInt() != state.color || !label->property("lampColor").isValid()) {
    const char* color = state.color == 3 ? "#f25f5c" : state.color == 2 ? "#ffc107" : state.color == 1 ? "#5cd68c" : "#91a1ae";
    label->setText(QStringLiteral("<span style=\"color:%1\">●</span>  %2").arg(color, label->property("lampName").toString()));
    label->setStyleSheet(QStringLiteral("color:#c5d0d8;background:#1d2630;"));
    label->setProperty("lampColor", state.color);
  }
  if (label->toolTip() != state.detail) label->setToolTip(state.detail);
}
}
