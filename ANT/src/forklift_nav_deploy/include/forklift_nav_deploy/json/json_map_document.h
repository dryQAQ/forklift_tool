#ifndef FORKLIFT_NAV_DEPLOY_JSON_MAP_DOCUMENT_H
#define FORKLIFT_NAV_DEPLOY_JSON_MAP_DOCUMENT_H

#include <optional>
#include <variant>

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <QVector>

#include "forklift_nav_deploy/json/json_types.h"

namespace forklift_nav {
namespace jsonv2 {

struct JsonPoint {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct JsonQuaternion {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;
};

struct JsonMeta {
    QString version = QStringLiteral("1.0");
    QString mapId;
    QString name = QStringLiteral("未命名地图");
    QString description;
    QString created;
    QString updated;
    QString creator;
    QJsonObject coordinateSystem{{QStringLiteral("type"), QStringLiteral("右手坐标系")},
                                 {QStringLiteral("unit"), QStringLiteral("米")}};
    QJsonObject extensions;
};

struct JsonNode {
    QString id;
    QString name;
    JsonPoint position;
    JsonQuaternion quaternion;
    int floor = 1;
    QJsonObject extensions;
};

using JsonEdgeId = std::variant<qint64, QString>;

struct JsonAvoidance {
    bool enabled = true;
    double left = 0.3;
    double right = 0.3;
    double front = 1.0;
    double rear = 0.5;
    QJsonObject extensions;
};

struct JsonPerception {
    QString name = QStringLiteral("standard");
    QStringList disabledSensors;
    QJsonObject extensions;
};

struct JsonCurve {
    double sampleDistance = 0.1;
    QVector<JsonPoint> controlPoints;
    QJsonObject extensions;
};

constexpr double kDefaultJsonEdgeMaxSpeed = 6.5;

struct JsonEdge {
    JsonEdgeId id = qint64(0);
    QString from;
    QString to;
    QString name;
    QStringList types{QStringLiteral("standard")};
    double maxSpeed = kDefaultJsonEdgeMaxSpeed;
    QString direction = QStringLiteral("ONE");
    std::optional<JsonAvoidance> avoidance;
    std::optional<bool> rotationAllowed;
    std::optional<double> maxAcceleration;
    std::optional<double> maxDeceleration;
    std::optional<double> maxLoad;
    QStringList allowedVehicles;
    std::optional<JsonPerception> perception;
    std::optional<JsonCurve> curve;
    QJsonObject extensions;
};

struct JsonAction {
    QString type;
    std::optional<double> params;
    QJsonObject extensions;
};

struct JsonGeometry {
    QString shape = QStringLiteral("box");
    JsonPoint size;
    JsonPoint posePosition;
    double poseYaw = 0.0;
    QJsonObject extensions;
};

struct JsonApproachProfile {
    double lateralDistance = 0.0;
    double longitudinalDistance = 0.0;
    double diagonalLongitudinalDistance = 0.0;
    QJsonObject extensions;
};

struct JsonActionRule {
    std::optional<QString> fromNodeId;
    std::optional<QString> toNodeId;
    QVector<JsonAction> actions;
    QJsonObject extensions;
};

struct JsonDetectModule {
    QString code;
    QString type;
    QJsonObject extensions;
};

struct JsonConnectAction {
    std::optional<QString> fromNodeId;
    std::optional<QString> toNodeId;
    QString action;
    std::optional<QString> doorMode;
    QString waitMode = QStringLiteral("none");
    double waitSec = 0.0;
    double timeoutSec = 0.0;
    QString maintainMode = QStringLiteral("once");
    double maintainPeriodSec = 0.0;
    QJsonObject extensions;
};

struct JsonConnectModule {
    QString code;
    QString type;
    std::optional<JsonGeometry> geometry;
    std::optional<QString> connectRole;
    QVector<JsonConnectAction> actions;
    QJsonObject extensions;
};

struct JsonLinkedAction {
    QString pointId;
    int actionIndex = 0;
    // 引用来源的绑定类型（ACTION/PRE_POINT）；空表示旧数据未标注。
    QString bindingType;
};

struct JsonActionBinding {
    QVector<JsonActionRule> actionRules;
    QJsonObject extensions;
};

struct JsonPrePointBinding {
    QStringList boundCarports;
    QVector<JsonActionRule> actionRules;
    QJsonObject extensions;
};

struct JsonChargeBinding {
    std::optional<JsonGeometry> geometry;
    QString chargerIp;
    QStringList boundVehicleIps;
    QStringList boundVehicleNames;
    QJsonObject extensions;
};

struct JsonStopBinding {
    QStringList boundVehicleIps;
    QStringList boundVehicleNames;
    QJsonObject extensions;
};

struct JsonDetectBinding {
    QVector<JsonDetectModule> modules;
    bool enabled = true;
    int actionType = 0;
    int actionMode = 0;
    QJsonObject extensions;
};

struct JsonConnectBinding {
    QVector<JsonConnectModule> modules;
    QJsonObject extensions;
};

struct JsonWaitBinding {
    int walkRequest = 0;
    QJsonObject extensions;
};

struct JsonStockBinding {
    std::optional<JsonGeometry> geometry;
    QJsonObject stockProperties;
    std::optional<JsonApproachProfile> approachProfile;
    QVector<JsonLinkedAction> linkedActions;
    QJsonObject extensions;
};

using JsonBindingPayload = std::variant<JsonActionBinding, JsonPrePointBinding,
                                        JsonChargeBinding, JsonStopBinding,
                                        JsonDetectBinding, JsonConnectBinding,
                                        JsonWaitBinding,
                                        JsonStockBinding>;

struct JsonBinding {
    QUuid rowId;
    QString pointId;
    QString pointName;
    QString type = QStringLiteral("ACTION");
    JsonBindingPayload payload = JsonActionBinding();
    QJsonObject extensions;
};

struct JsonZoneMember {
    QString type = QStringLiteral("node_group");
    QString name;
    QString id;
    QStringList nodes;
    QJsonObject properties;
    QJsonObject extensions;
};

struct JsonZone {
    QString id;
    QString name;
    QString type = QStringLiteral("GENERIC");
    QVector<JsonZoneMember> members;
    QStringList subTypes;
    QJsonObject properties;
    QJsonObject extensions;
};

struct JsonLandmark {
    QString id;
    QString name;
    QString type = QStringLiteral("REFLECTOR");
    QString nodeId;
    QString zoneId;
    std::optional<double> height;
    std::optional<double> theta;
    QJsonObject properties;
    QJsonObject extensions;
};

struct JsonMapDocument {
    JsonMeta meta;
    QVector<JsonNode> nodes;
    QVector<JsonEdge> edges;
    QVector<JsonBinding> bindings;
    QVector<JsonZone> zones;
    QVector<JsonLandmark> landmarks;
    QStringList missingFiles;

    QMap<QString, int> nodeIndex() const;
    const JsonNode* node(const QString& id) const;
    JsonNode* node(const QString& id);
};

class JsonMapCodec {
public:
    static JsonMapDocument decode(const JsonBundle& bundle);
    static JsonBundle encode(const JsonMapDocument& document);

    static QJsonObject encodeNode(const JsonNode& node);
    static QJsonObject encodeEdge(const JsonEdge& edge);
    static QJsonObject encodeBinding(const JsonBinding& binding);
    static QJsonObject encodeZone(const JsonZone& zone);
    static QJsonObject encodeLandmark(const JsonLandmark& landmark);

    static bool decodeNode(const QJsonObject& object, JsonNode* node);
    static bool decodeEdge(const QJsonObject& object, JsonEdge* edge);
    static bool decodeBinding(const QJsonObject& object, JsonBinding* binding);
    static bool decodeZone(const QJsonObject& object, JsonZone* zone);
    static bool decodeLandmark(const QJsonObject& object, JsonLandmark* landmark);
};

QString edgeIdText(const JsonEdgeId& id);

/**
 * @brief 边 ID 的稳定文本键，用于跨下标变化（删除/拆分路径后重排）引用边。
 */
QString edgeIdKey(const JsonEdgeId& id);

/**
 * @brief 库位绑定中 linkedActions 的序号重排结果。
 */
struct LinkedActionRemapResult {
    QJsonObject object;
    int updated = 0;
    QStringList removed;
    bool changed() const { return updated > 0 || !removed.isEmpty(); }
};

/**
 * @brief 把 STOCK 绑定里指向 actionPointId 的动作序号，按 oldToNewIndex 重映射。
 *
 * @param stockBinding  已编码的 STOCK 绑定对象（可直接写回 bindings.json）。
 * @param actionPointId 被编辑的动作点节点 ID。
 * @param bindingType   被编辑的绑定类型（ACTION/PRE_POINT）。
 * @param legacyApplies 该点是否只有这一条动作类绑定；为 true 时未标注类型的旧引用
 *                      仍按旧行为参与重映射，为 false 时保持原样。
 * @param oldToNewIndex 旧动作序号 -> 新动作序号；-1 表示该动作已被删除。
 *
 * 只重映射 bindingType 与被编辑绑定一致的引用（未标注类型的旧引用由
 * legacyApplies 决定）。不在映射范围内的旧序号保持原样，交由既有校验报错，
 * 避免静默改写未知引用。
 */
LinkedActionRemapResult remapLinkedActionIndices(
    const QJsonObject& stockBinding, const QString& actionPointId,
    const QString& bindingType, bool legacyApplies,
    const QVector<int>& oldToNewIndex);

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
