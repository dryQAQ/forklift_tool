#ifndef FORKLIFT_NAV_DEPLOY_UI_POSE_RENDER_AXES_H
#define FORKLIFT_NAV_DEPLOY_UI_POSE_RENDER_AXES_H

#include <cmath>

namespace forklift_nav {

struct PoseRenderAxes {
    double qx = 0.0;
    double qy = 0.0;
    double qz = 0.0;
    double qw = 1.0;
    double r00 = 1.0;
    double r01 = 0.0;
    double r02 = 0.0;
    double r10 = 0.0;
    double r11 = 1.0;
    double r12 = 0.0;
    double r20 = 0.0;
    double r21 = 0.0;
    double r22 = 1.0;
};

inline PoseRenderAxes poseRenderAxes(double qx, double qy, double qz, double qw) {
    PoseRenderAxes axes;
    const double norm = std::sqrt(qx*qx + qy*qy + qz*qz + qw*qw);
    if (!std::isfinite(norm) || norm < 1e-9) {
        qx = qy = qz = 0.0;
        qw = 1.0;
    } else {
        qx /= norm;
        qy /= norm;
        qz /= norm;
        qw /= norm;
    }
    axes.qx = qx;
    axes.qy = qy;
    axes.qz = qz;
    axes.qw = qw;

    // Preserve the established TXT/RViz display convention.
    axes.r00 = 1.0 - 2.0 * (qy*qy + qz*qz);
    axes.r01 = 2.0 * (qx*qy + qz*qw);
    axes.r02 = 2.0 * (qx*qz - qy*qw);
    axes.r10 = 2.0 * (qx*qy - qz*qw);
    axes.r11 = 1.0 - 2.0 * (qx*qx + qz*qz);
    axes.r12 = 2.0 * (qy*qz + qx*qw);
    axes.r20 = 2.0 * (qx*qz + qy*qw);
    axes.r21 = 2.0 * (qy*qz - qx*qw);
    axes.r22 = 1.0 - 2.0 * (qx*qx + qy*qy);
    return axes;
}

}  // namespace forklift_nav

#endif
