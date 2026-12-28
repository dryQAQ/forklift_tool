#pragma once
#include <QString>
#include <QMap>
#include <QRegularExpression>
namespace forklift_perception_console {
// 中文操作诊断；未知英文保留在弹窗技术详情。 / Translate known errors with a Chinese fallback.
inline QString translateConsoleMessage(QString text) {
  const QMap<QString, QString> translations{
    {"PROFILE_ALREADY_EXISTS", "参数集已存在，请使用其他标识"},
    {"DISPLAY_NAME_EMPTY", "参数集显示名称不能为空"},
    {"PROFILE_STAGING_ALREADY_EXISTS", "存在未完成的新建操作，请检查存档目录"},
    {"ROUTE_PROFILE_ALREADY_EXISTS", "路线参数集已存在"},
    {"SUITE_NOT_FOUND", "未找到参数套件"},
    {"SUITE_STAGING_ALREADY_EXISTS", "存在未完成的保存操作，请检查存档目录"},
    {"FILTER_READY_TIMEOUT", "点云过滤节点就绪超时"},
    {"SNAPSHOT_IDENTITY_MISMATCH", "三个参数快照的身份不一致"},
    {"REVISION_EXHAUSTED", "参数版本编号已耗尽"},
    {"ROUTE_SEGMENT_INVALID", "路线段无效"},
    {"REVISION_CONFLICT", "运行参数已改变，请重新载入编辑基线"},
    {"POINTCLOUD_INVALID_OR_STALE", "点云无效或超时"},
    {"PROFILE_ID_INVALID", "参数集标识无效"},
    {"SUITE_ID_INVALID", "参数套件标识无效"},
    {"SUITE_VERSION_INVALID", "参数套件版本无效"},
    {"REFERENCE_POINT_MODE_INVALID", "参考点模式无效"},
    {"REFERENCE_POINT_INVALID", "参考点坐标无效"},
    {"BOX_GEOMETRY_INVALID", "停车框与减速框的相对位置不合法"},
    {"BOX_INVALID", "区域框尺寸或位置无效"},
    {"GROUP_INVALID", "区域组标识无效或重复"},
    {"SOURCE_INVALID", "点云来源无效"},
    {"DIRECTION_INVALID", "防护方向缺失、重复或无效"},
    {"PROFILE_NOT_FOUND", "未找到参数集"},
    {"SUITE_IMMUTABLE", "参数套件只读"},
    {"PROFILE_ACTIVE", "当前运行 Profile 不能删除，请先切换运行参数"},
    {"PROFILE_SWITCH_PENDING", "该 Profile 正在切换，暂时不能删除"},
    {"PROFILE_DEFAULT_CANNOT_DELETE", "默认 Profile 不能删除"},
    {"PROFILE_NOT_FOUND", "未找到要删除的 Profile"},
    {"PROFILE_ROUTE_CONFIG_INVALID", "路线 Profile 配置无效，无法删除"},
    {"PROFILE_DELETE_STAGING_ALREADY_EXISTS", "发现未完成的 Profile 删除操作，请先检查配置目录"},
    {"PROFILE_DELETED_BACKUP_CLEANUP_FAILED", "Profile 已删除，但备份目录清理失败"}
  };
  const QString original = text;
  for (auto it = translations.cbegin(); it != translations.cend(); ++it) text.replace(it.key(), it.value());
  // 只翻译诊断字段，保留标识、话题和数值原文。 / Preserve IDs, topics and values.
  const QMap<QString, QString> fields{{"directions", "防护方向"},
      {"reference_point", "参考点"}, {"stop_boxes", "停车框"},
      {"decel_boxes", "减速框"}, {"cloud_source", "点云来源"}};
  for (auto it = fields.cbegin(); it != fields.cend(); ++it)
    text.replace(QRegularExpression("(?<![A-Za-z0-9_/])" + it.key() + "(?![A-Za-z0-9_/])"), it.value());
  text.replace("min 必须小于 max", "最小值必须小于最大值");
  // 无法辨认的代码或英文句子不作为主提示。 / Hide unrecognized diagnostics from the main text.
  if (text.contains(QRegularExpression("\\b[A-Z][A-Z0-9]+_[A-Z0-9_]+\\b")) ||
      (!text.contains(QRegularExpression("[\\x{4e00}-\\x{9fff}]"))))
    return QStringLiteral("操作未完成，请检查参数及配置管理服务；展开详情可查看诊断信息。");
  if (original == text && text.contains(QRegularExpression("[A-Za-z]{3,} [A-Za-z]{3,}")))
    return QStringLiteral("操作未完成，服务返回异常；展开详情可查看诊断信息。");
  return text;
}
}
