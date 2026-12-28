#pragma once
#include <QString>
#include <QFile>
#include <QMetaType>
#include <QStringList>
#include <array>
#include <forklift_3d_protection/SafetyFeedback.h>
#include "forklift_perception_console/status_display.h"
namespace forklift_perception_console {
// 灯态快照：只传递值，无 ROS 句柄。 / Value-only indicator snapshot.
struct IndicatorState {
  int color{0}; // 0 灰/gray, 1 绿/green, 2 黄/yellow, 3 红/red
  QString detail{QStringLiteral("等待数据")};
};
// 读取版本；缺失或空文件返回未知。 / Read version with a nonfatal fallback.
inline QString readConsoleVersion(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return QStringLiteral("未知版本");
  const QString value = QString::fromUtf8(file.readAll()).trimmed();
  return value.isEmpty() ? QStringLiteral("未知版本") : value;
}
// 将状态转换为中文详情。 / Translate safety level for operators.
inline QString levelChinese(const std::string& level) {
  if (level == "CLEAR") return QStringLiteral("正常");
  if (level == "DISABLED") return QStringLiteral("未启用");
  if (level == "STOP") return QStringLiteral("停车区域触发");
  if (level == "DECELERATE") return QStringLiteral("减速区域触发");
  return QStringLiteral("状态未知");
}
// 总体安全灯；禁用仍检查健康状态。 / Aggregate safety light from status.
inline IndicatorState safetyIndicator(const std::string& level,
    const std::string& health, const std::string& action, bool consistent) {
  const bool valid = isHealthyProtectionInput(level, health, action, consistent);
  if (!valid) return {3, QStringLiteral("状态异常、输入无效或配置不一致")};
  if (level == "DISABLED") return {0, levelChinese(level)};
  if (level == "STOP" || level == "UNKNOWN" || action == "ACTION_STOP")
    return {3, levelChinese(level)};
  if (level == "DECELERATE" || action == "ACTION_DECELERATE")
    return {2, levelChinese(level)};
  return {1, levelChinese(level)};
}
// 按方向聚合所有组，后方左右叉臂共用一个灯。 / Aggregate all groups per direction.
inline std::array<IndicatorState, 4> directionIndicators(
    const forklift_3d_protection::SafetyFeedback& feedback) {
  std::array<IndicatorState, 4> result;
  const std::array<std::string, 4> names{{"front", "rear", "left", "right"}};
  for (std::size_t i = 0; i < names.size(); ++i) {
    bool found = false;
    QStringList details;
    for (const auto& region : feedback.regions) {
      if (region.direction != names[i]) continue;
      found = true;
      if (!region.enabled) continue;
      const bool fault = !region.data_valid || isAbnormalRegionLevel(region.level) || region.level == "STOP";
      const int color = fault ? 3 : region.level == "DECELERATE" ? 2 : 1;
      result[i].color = qMax(result[i].color, color);
      details.append(QString::fromStdString(region.group_id) + QStringLiteral("：") +
          (!region.data_valid ? QStringLiteral("点云无效或超时") : levelChinese(region.level)));
    }
    result[i].detail = details.isEmpty() ? (found ? QStringLiteral("未启用") : QStringLiteral("等待数据")) : details.join(QStringLiteral("；"));
  }
  return result;
}
} // namespace forklift_perception_console
Q_DECLARE_METATYPE(forklift_perception_console::IndicatorState)
