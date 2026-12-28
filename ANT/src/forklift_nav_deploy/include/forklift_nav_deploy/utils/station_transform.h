/**
 * @file station_transform.h
 * @brief 站点位姿变换的共用数学函数（TXT 与 JSON 两页共用）
 *
 * 用途：框选整体旋转等「位置 + 朝向」一起改的功能，两套协议页共用同一套公式，
 * 避免三处各自实现导致数值漂移。全部为 header-only 内联函数，无需链接。
 *
 * 旋转约定（与工程既有实现一致）：
 * - 右手坐标系、Z 轴向上、逆时针为正（radians > 0 为逆时针）；
 * - 地图站点只有平面朝向（yaw）语义，朝向变换只保留 yaw 分量。
 */
#ifndef FORKLIFT_NAV_DEPLOY_UTILS_STATION_TRANSFORM_H
#define FORKLIFT_NAV_DEPLOY_UTILS_STATION_TRANSFORM_H

#include <cmath>

namespace forklift_nav {

/**
 * @brief XY 平面绕中心旋转（Z 保持不变）
 * @param x,y       待旋转点坐标（原地修改）
 * @param centerX   旋转中心 X
 * @param centerY   旋转中心 Y
 * @param radians   旋转角度（弧度），正值为逆时针
 */
inline void rotatePointAroundXY(double& x, double& y,
                                double centerX, double centerY, double radians) {
    const double dx = x - centerX;
    const double dy = y - centerY;
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    x = centerX + dx * c - dy * s;
    y = centerY + dx * s + dy * c;
}

/**
 * @brief 在既有四元数上叠加绕 Z 轴的 yaw 增量（只保留 yaw 语义）
 * @param qx,qy,qz,qw 待修改的四元数（原地修改）
 * @param yawRadians  增量偏航角（弧度），正值为逆时针
 *
 * 实现与既有 RotateStationsCommand / 方案 3.2 保持一致：
 * 从四元数提取 yaw -> 叠加增量 -> 归一化到 [-PI, PI] -> 重建纯 yaw 四元数。
 * 只保留平面朝向语义，丢弃可能残留的 roll/pitch 分量。
 */
inline void addYawToQuaternion(double& qx, double& qy, double& qz, double& qw,
                               double yawRadians) {
    const double siny_cosp = 2.0 * (qw * qz + qx * qy);
    const double cosy_cosp = 1.0 - 2.0 * (qy * qy + qz * qz);
    double yaw = std::atan2(siny_cosp, cosy_cosp) + yawRadians;

    // 归一化到 [-PI, PI]
    while (yaw > M_PI) yaw -= 2.0 * M_PI;
    while (yaw < -M_PI) yaw += 2.0 * M_PI;

    // 重建只含 yaw 分量的四元数
    qx = 0.0;
    qy = 0.0;
    qz = std::sin(yaw * 0.5);
    qw = std::cos(yaw * 0.5);
}

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_UTILS_STATION_TRANSFORM_H
