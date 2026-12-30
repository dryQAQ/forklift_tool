#ifndef FORKLIFT_NAV_DEPLOY_UTILS_STATION_ALIGN_H
#define FORKLIFT_NAV_DEPLOY_UTILS_STATION_ALIGN_H

#include <cmath>

#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include "forklift_nav_deploy/json/json_batch_node_generator.h"

namespace forklift_nav {
namespace station_align {

constexpr double kPi = 3.14159265358979323846;

/**
 * @brief 解析站点 ID 文本。
 *
 * 支持英文/中文逗号、顿号、分号、分号全角与任意空白分隔；去空、保序去重。
 */
inline QStringList parseNodeIds(const QString& text) {
    static const QRegularExpression separator(QStringLiteral("[\\s,，、;；]+"));
    QStringList result;
    const QStringList parts = text.split(separator, QString::SkipEmptyParts);
    for (const QString& part : parts) {
        const QString id = part.trimmed();
        if (id.isEmpty() || result.contains(id)) continue;
        result.push_back(id);
    }
    return result;
}

/**
 * @brief 基准站点朝向 + 8 个方向角 => 参考直线的地图绝对角（弧度）。
 *
 * 以基准站点自身的朝向为 0°，前=+0°、后=+180°、左=+90°、右=-90°，
 * 四个斜向为 ±45°、±135°。自定义角度则直接作为地图绝对角。
 */
inline double lineAngleRadians(double referenceYawRadians,
                               jsonv2::JsonBatchNodeDirection direction,
                               double customAngleDegrees) {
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

/** @brief 相对基准朝向的方向偏移角（度），用于界面上展示“基准朝向 + 方向角”。 */
inline double directionOffsetDegrees(jsonv2::JsonBatchNodeDirection direction) {
    switch (direction) {
        case jsonv2::JsonBatchNodeDirection::Forward: return 0.0;
        case jsonv2::JsonBatchNodeDirection::Backward: return 180.0;
        case jsonv2::JsonBatchNodeDirection::Left: return 90.0;
        case jsonv2::JsonBatchNodeDirection::Right: return -90.0;
        case jsonv2::JsonBatchNodeDirection::ForwardLeft: return 45.0;
        case jsonv2::JsonBatchNodeDirection::ForwardRight: return -45.0;
        case jsonv2::JsonBatchNodeDirection::BackwardLeft: return 135.0;
        case jsonv2::JsonBatchNodeDirection::BackwardRight: return -135.0;
        case jsonv2::JsonBatchNodeDirection::CustomAngle: return 0.0;
    }
    return 0.0;
}

/** @brief 点相对参考点的沿线分量（沿参考方向为正）。 */
inline double alongDistance(double x, double y,
                            double referenceX, double referenceY,
                            double lineAngleRadians) {
    return (x - referenceX) * std::cos(lineAngleRadians) +
           (y - referenceY) * std::sin(lineAngleRadians);
}

/** @brief 点相对参考直线的横向偏移（n = (-sinθ, cosθ) 方向为正）。 */
inline double lateralOffset(double x, double y,
                            double referenceX, double referenceY,
                            double lineAngleRadians) {
    return -(x - referenceX) * std::sin(lineAngleRadians) +
           (y - referenceY) * std::cos(lineAngleRadians);
}

/**
 * @brief 把点放到参考直线上指定的沿线距离处。
 *
 * keepLateralOffset 为 true 时保留原横向偏移，只调整沿线距离；
 * 为 false 时完全落到参考直线上。
 */
inline void placeAtAlongDistance(double& x, double& y,
                                 double referenceX, double referenceY,
                                 double lineAngleRadians, double alongDist,
                                 bool keepLateralOffset) {
    const double c = std::cos(lineAngleRadians);
    const double s = std::sin(lineAngleRadians);
    const double lateral = keepLateralOffset
        ? lateralOffset(x, y, referenceX, referenceY, lineAngleRadians)
        : 0.0;
    x = referenceX + alongDist * c - lateral * s;
    y = referenceY + alongDist * s + lateral * c;
}

/** @brief 把点沿垂直于参考直线的方向投影到过 (referenceX, referenceY) 的直线上。 */
inline void projectPointOntoLine(double& x, double& y,
                                 double referenceX, double referenceY,
                                 double lineAngleRadians) {
    placeAtAlongDistance(x, y, referenceX, referenceY, lineAngleRadians,
                         alongDistance(x, y, referenceX, referenceY, lineAngleRadians),
                         false);
}

}  // namespace station_align
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_UTILS_STATION_ALIGN_H
