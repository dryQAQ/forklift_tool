#ifndef FORKLIFT_NAV_DEPLOY_JSON_EDGE_TYPES_H
#define FORKLIFT_NAV_DEPLOY_JSON_EDGE_TYPES_H

#include <QSet>
#include <QString>
#include <QVector>

namespace forklift_nav {
namespace jsonv2 {

struct JsonEdgeTypeDescriptor {
    QString key;
    QString displayName;
};

inline const QVector<JsonEdgeTypeDescriptor>& jsonEdgeTypeDescriptors() {
    static const QVector<JsonEdgeTypeDescriptor> descriptors{
        {QStringLiteral("standard"), QStringLiteral("标准")},
        {QStringLiteral("offset"), QStringLiteral("偏移")},
        {QStringLiteral("charge"), QStringLiteral("充电")},
        {QStringLiteral("elevator_access"), QStringLiteral("电梯")},
        {QStringLiteral("narrow"), QStringLiteral("窄道")},
        {QStringLiteral("reverse"), QStringLiteral("倒着走")},
        {QStringLiteral("slope_up"), QStringLiteral("上坡")},
        {QStringLiteral("slope_down"), QStringLiteral("下坡")},
        {QStringLiteral("tight_turn"), QStringLiteral("急转弯")},
        {QStringLiteral("large_turn_right_only"), QStringLiteral("仅右转")},
        {QStringLiteral("large_turn_left_only"), QStringLiteral("仅左转")},
        {QStringLiteral("turn_angle_forward_reverse"), QStringLiteral("航向自适应行驶")},
        {QStringLiteral("intersection"), QStringLiteral("交叉路口")},
        {QStringLiteral("blind_spot"), QStringLiteral("盲区")},
        {QStringLiteral("uneven"), QStringLiteral("路面不平")},
        {QStringLiteral("wet"), QStringLiteral("湿滑")}};
    return descriptors;
}

inline const QSet<QString>& supportedJsonEdgeTypes() {
    static const QSet<QString> types = []() {
        QSet<QString> result;
        for (const JsonEdgeTypeDescriptor& descriptor : jsonEdgeTypeDescriptors())
            result.insert(descriptor.key);
        return result;
    }();
    return types;
}

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
