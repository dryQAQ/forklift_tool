/**
 * @file station_align.h
 * @brief 站点位置对齐的共用纯函数（无 UI / 无 ROS 依赖）
 *
 * 用途：部署工具页「对齐站点」与 JSON 编辑器的程序化对齐共用同一套输入解析、
 * 方向角换算和投影公式，避免 UI 与测试各写一份导致数值漂移。
 *
 * 对齐约定（与产品确认一致）：
 * - 只改 XY；Z、楼层、站点朝向（yaw）不变。
 * - 参考直线过基准站点；方向角 θ 是地图坐标系中从 +X 逆时针的角度。
 * - 前/后/左/右（以及左前/右前/左后/右后）以基准站点自身 yaw 为基准；
 *   自定义角度是地图绝对角，与「批量添加站点」保持一致。
 * - 对齐时把待对齐站点垂直投影到参考线（保留沿线距离）；统一间隔时先按
 *   距基准点由近到远、同距离按地图方位角排序，再沿最近目标方向按固定间距排布。
 */
#ifndef FORKLIFT_NAV_DEPLOY_UTILS_STATION_ALIGN_H
#define FORKLIFT_NAV_DEPLOY_UTILS_STATION_ALIGN_H

#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <cmath>

#include "forklift_nav_deploy/json/json_batch_node_generator.h"

namespace forklift_nav {
namespace station_align {

/**
 * @brief 解析「对齐站点」模式2输入的站点 ID 列表。
 *
 * 分隔符：英文逗号、中文逗号、顿号、英文/中文分号、空白（空格、制表、换行）。
 * 去掉空项，并按输入顺序去重。
 */
inline QStringList parseNodeIds(const QString& text) {
    static const QRegularExpression separator(QStringLiteral("[,，、;；\\s]+"));
    QStringList result;
    const QStringList parts = text.split(separator, QString::SkipEmptyParts);
    result.reserve(parts.size());
    for (const QString& part : parts) {
        const QString id = part.trimmed();
        if (!id.isEmpty() && !result.contains(id)) result.push_back(id);
    }
    return result;
}

/**
 * @brief 把「对齐方向」换算成地图坐标系中的参考直线方向角（弧度）。
 *
 * @param referenceYawRadians 基准站点自身朝向（jsonQuaternionYaw 的结果）。
 * @param direction          前/后/左/右/左前/右前/左后/右后/自定义角度。
 * @param customAngleDegrees 仅 CustomAngle 使用，地图绝对角（度）。
 */
inline double lineAngleRadians(double referenceYawRadians,
                               jsonv2::JsonBatchNodeDirection direction,
                               double customAngleDegrees) {
    constexpr double kPi = 3.14159265358979323846;
    switch (direction) {
    case jsonv2::JsonBatchNodeDirection::Forward:
        return referenceYawRadians;
    case jsonv2::JsonBatchNodeDirection::Backward:
        return referenceYawRadians + kPi;
    case jsonv2::JsonBatchNodeDirection::Left:
        return referenceYawRadians + kPi / 2.0;
    case jsonv2::JsonBatchNodeDirection::Right:
        return referenceYawRadians - kPi / 2.0;
    case jsonv2::JsonBatchNodeDirection::ForwardLeft:
        return referenceYawRadians + kPi / 4.0;
    case jsonv2::JsonBatchNodeDirection::ForwardRight:
        return referenceYawRadians - kPi / 4.0;
    case jsonv2::JsonBatchNodeDirection::BackwardLeft:
        return referenceYawRadians + 3.0 * kPi / 4.0;
    case jsonv2::JsonBatchNodeDirection::BackwardRight:
        return referenceYawRadians - 3.0 * kPi / 4.0;
    case jsonv2::JsonBatchNodeDirection::CustomAngle:
        return customAngleDegrees * kPi / 180.0;
    }
    return referenceYawRadians;
}

/**
 * @brief 点 (x, y) 相对基准点沿参考方向的有符号距离 t（米）。
 *
 * 参考方向由 radians 指定（地图坐标系从 +X 逆时针）；横向分量不计入。
 */
inline double alongDistance(double x, double y, double originX, double originY,
                            double radians) {
    return (x - originX) * std::cos(radians) + (y - originY) * std::sin(radians);
}

/**
 * @brief 地图平面方位角：从 +X 逆时针、归一化到 [0, 2π)。
 *
 * 目标站点排序在距离相同时使用该角度；与站点 ID、输入顺序无关。
 */
inline double normalizedAzimuth(double dx, double dy) {
    constexpr double kTwoPi = 6.28318530717958647692;
    double angle = std::atan2(dy, dx);
    if (angle < 0.0) angle += kTwoPi;
    return angle;
}

/**
 * @brief 点 (x, y) 相对基准点在参考方向法线上的有符号横向偏移 s（米）。
 *
 * 法线 n = (-sin(radians), cos(radians))；沿线分量不计入。
 */
inline double lateralDistance(double x, double y, double originX, double originY,
                              double radians) {
    return -(x - originX) * std::sin(radians) + (y - originY) * std::cos(radians);
}

/**
 * @brief 把点放到「过基准点、方向角 radians」的参考线上指定沿线距离处。
 *
 * @param x,y              待修改的点（原地修改）
 * @param originX,originY  基准点
 * @param along            目标沿线距离（米）
 * @param radians          参考方向角（弧度）
 * @param keepLateralOffset true = 保留点原来的横向偏移（用于「取消启用对齐但
 *                         启用统一间隔」）；false = 投影到参考线上（原行为）
 */
inline void placeAtAlongDistance(double& x, double& y,
                                 double originX, double originY,
                                 double along, double radians,
                                 bool keepLateralOffset) {
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    double lateral = 0.0;
    if (keepLateralOffset) {
        lateral = -(x - originX) * s + (y - originY) * c;
    }
    x = originX + along * c - lateral * s;
    y = originY + along * s + lateral * c;
}

/**
 * @brief 把点 (x, y) 垂直投影到「过 (originX, originY)、方向角 radians」的直线上。
 *
 * 沿线距离保持不变；Z 由调用方维护。原点坐标本身投影后不变。
 * 等价于 placeAtAlongDistance(..., keepLateralOffset=false)。
 */
inline void projectPointOntoLine(double& x, double& y,
                                 double originX, double originY,
                                 double radians) {
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    const double dx = x - originX;
    const double dy = y - originY;
    const double along = dx * c + dy * s;
    x = originX + along * c;
    y = originY + along * s;
}

}  // namespace station_align
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_UTILS_STATION_ALIGN_H
