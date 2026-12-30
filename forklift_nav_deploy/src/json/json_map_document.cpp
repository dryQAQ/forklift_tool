#include "forklift_nav_deploy/json/json_map_document.h"

#include <cmath>

#include <QJsonArray>

namespace forklift_nav {
namespace jsonv2 {

namespace {

QJsonObject extensionsOf(QJsonObject object, const QStringList& knownKeys) {
    for (const QString& key : knownKeys) object.remove(key);
    return object;
}

QJsonObject pointObject(const JsonPoint& point) {
    return QJsonObject{{"x", point.x}, {"y", point.y}, {"z", point.z}};
}

JsonPoint pointFromObject(const QJsonObject& object) {
    return JsonPoint{object.value("x").toDouble(), object.value("y").toDouble(),
                     object.value("z").toDouble()};
}

bool hasNumbers(const QJsonObject& object, const QStringList& keys) {
    for (const QString& key : keys) {
        if (!object.value(key).isDouble()) return false;
    }
    return true;
}

bool isStringArrayValue(const QJsonValue& value, bool allowEmpty = true) {
    if (!value.isArray() || (!allowEmpty && value.toArray().isEmpty())) return false;
    for (const QJsonValue& item : value.toArray()) {
        if (!item.isString()) return false;
    }
    return true;
}

QStringList stringList(const QJsonValue& value) {
    QStringList result;
    for (const QJsonValue& item : value.toArray()) {
        if (item.isString()) result.push_back(item.toString());
    }
    return result;
}

QJsonArray stringArray(const QStringList& values) {
    QJsonArray result;
    for (const QString& value : values) result.append(value);
    return result;
}

QVector<JsonAction> actionsFromArray(const QJsonArray& values) {
    QVector<JsonAction> result;
    for (const QJsonValue& value : values) {
        if (!value.isObject()) continue;
        const QJsonObject object = value.toObject();
        JsonAction action;
        action.type = object.value("type").toString();
        if (object.contains("params") && object.value("params").isDouble())
            action.params = object.value("params").toDouble();
        action.extensions = extensionsOf(object, {"type", "params"});
        result.push_back(action);
    }
    return result;
}

QJsonArray actionsToArray(const QVector<JsonAction>& actions) {
    QJsonArray result;
    for (const JsonAction& action : actions) {
        QJsonObject object = action.extensions;
        object["type"] = action.type;
        if (action.params) object["params"] = *action.params;
        result.append(object);
    }
    return result;
}

std::optional<JsonGeometry> geometryFromObject(const QJsonValue& value) {
    if (!value.isObject()) return std::nullopt;
    const QJsonObject object = value.toObject();
    const QJsonObject size = object.value("size").toObject();
    const QJsonObject pose = object.value("pose").toObject();
    const QJsonObject position = pose.value("position").toObject();
    JsonGeometry geometry;
    geometry.shape = object.value("shape").toString(QStringLiteral("box"));
    geometry.size = pointFromObject(size);
    geometry.posePosition = pointFromObject(position);
    geometry.poseYaw = pose.value("yaw").toDouble();
    geometry.extensions = extensionsOf(object, {"shape", "size", "pose"});
    return geometry;
}

QJsonObject geometryToObject(const JsonGeometry& geometry) {
    QJsonObject object = geometry.extensions;
    object["shape"] = geometry.shape;
    object["size"] = pointObject(geometry.size);
    object["pose"] = QJsonObject{
        {"position", pointObject(geometry.posePosition)}, {"yaw", geometry.poseYaw}};
    return object;
}

QVector<JsonActionRule> actionRulesFromArray(const QJsonArray& values) {
    QVector<JsonActionRule> result;
    for (const QJsonValue& value : values) {
        if (!value.isObject()) continue;
        const QJsonObject object = value.toObject();
        JsonActionRule rule;
        rule.extensions = extensionsOf(object, {"actions"});
        if (object.value("fromNodeId").isString() &&
            !object.value("fromNodeId").toString().isEmpty()) {
            rule.fromNodeId = object.value("fromNodeId").toString();
            rule.extensions.remove(QStringLiteral("fromNodeId"));
        }
        if (object.value("toNodeId").isString() &&
            !object.value("toNodeId").toString().isEmpty()) {
            rule.toNodeId = object.value("toNodeId").toString();
            rule.extensions.remove(QStringLiteral("toNodeId"));
        }
        rule.actions = actionsFromArray(object.value("actions").toArray());
        result.push_back(rule);
    }
    return result;
}

QJsonArray actionRulesToArray(const QVector<JsonActionRule>& rules) {
    QJsonArray result;
    for (const JsonActionRule& rule : rules) {
        QJsonObject object = rule.extensions;
        if (rule.fromNodeId && !rule.fromNodeId->isEmpty())
            object["fromNodeId"] = *rule.fromNodeId;
        if (rule.toNodeId && !rule.toNodeId->isEmpty())
            object["toNodeId"] = *rule.toNodeId;
        object["actions"] = actionsToArray(rule.actions);
        result.append(object);
    }
    return result;
}

JsonConnectAction connectActionFromObject(const QJsonObject& object) {
    JsonConnectAction action;
    if (object.value("fromNodeId").isString() && !object.value("fromNodeId").toString().isEmpty())
        action.fromNodeId = object.value("fromNodeId").toString();
    if (object.value("toNodeId").isString() && !object.value("toNodeId").toString().isEmpty())
        action.toNodeId = object.value("toNodeId").toString();
    action.action = object.value("action").toString();
    if (object.value("doorMode").isString() && !object.value("doorMode").toString().isEmpty())
        action.doorMode = object.value("doorMode").toString();
    action.waitMode = object.value("waitMode").toString(QStringLiteral("none"));
    action.waitSec = object.value("waitSec").toDouble();
    action.timeoutSec = object.value("timeoutSec").toDouble();
    action.maintainMode = object.value("maintainMode").toString(QStringLiteral("once"));
    action.maintainPeriodSec = object.value("maintainPeriodSec").toDouble();
    action.extensions = extensionsOf(object, {"fromNodeId", "toNodeId", "action", "doorMode",
                                               "waitMode", "waitSec", "timeoutSec", "maintainMode",
                                               "maintainPeriodSec"});
    return action;
}

QJsonObject connectActionToObject(const JsonConnectAction& action, bool elevator) {
    QJsonObject object = action.extensions;
    if (action.fromNodeId && !action.fromNodeId->isEmpty()) object["fromNodeId"] = *action.fromNodeId;
    if (action.toNodeId && !action.toNodeId->isEmpty()) object["toNodeId"] = *action.toNodeId;
    object["action"] = action.action;
    if (elevator && action.doorMode && !action.doorMode->isEmpty()) object["doorMode"] = *action.doorMode;
    object["waitMode"] = action.waitMode;
    object["waitSec"] = action.waitSec;
    object["timeoutSec"] = action.timeoutSec;
    object["maintainMode"] = action.maintainMode;
    object["maintainPeriodSec"] = action.maintainPeriodSec;
    return object;
}

std::optional<JsonApproachProfile> approachProfileFromStock(const QJsonObject& stock) {
    if (!stock.value("approachProfile").isObject()) return std::nullopt;
    const QJsonObject object = stock.value("approachProfile").toObject();
    JsonApproachProfile profile;
    profile.lateralDistance = object.value("lateralDistance").toDouble();
    profile.longitudinalDistance = object.value("longitudinalDistance").toDouble();
    profile.diagonalLongitudinalDistance = object.value("diagonalLongitudinalDistance").toDouble();
    profile.extensions = extensionsOf(object, {"lateralDistance", "longitudinalDistance",
                                                "diagonalLongitudinalDistance"});
    return profile;
}

QJsonObject approachProfileToObject(const JsonApproachProfile& profile) {
    QJsonObject object = profile.extensions;
    object["lateralDistance"] = profile.lateralDistance;
    object["longitudinalDistance"] = profile.longitudinalDistance;
    object["diagonalLongitudinalDistance"] = profile.diagonalLongitudinalDistance;
    return object;
}

JsonMeta metaFromObject(const QJsonObject& object) {
    JsonMeta meta;
    meta.version = object.value("version").toString(QStringLiteral("1.0"));
    meta.mapId = object.value("map_id").toString();
    meta.name = object.value("name").toString();
    meta.description = object.value("description").toString();
    meta.created = object.value("created").toString();
    meta.updated = object.value("updated").toString();
    meta.creator = object.value("creator").toString();
    meta.coordinateSystem = object.value("coordinateSystem").toObject();
    meta.extensions = extensionsOf(object, {"schemaVersion", "version", "mapId", "map_id", "name",
                                            "description", "created", "updated", "creator",
                                            "coordinateSystem", "summary"});
    return meta;
}

QJsonObject metaToObject(const JsonMeta& meta, const JsonMapDocument& document) {
    QJsonObject object = meta.extensions;
    object.remove("schemaVersion");
    object.remove("mapId");
    object["version"] = meta.version;
    if (!meta.mapId.isEmpty()) object["map_id"] = meta.mapId;
    object["name"] = meta.name;
    if (!meta.description.isEmpty()) object["description"] = meta.description;
    if (!meta.created.isEmpty()) object["created"] = meta.created;
    if (!meta.updated.isEmpty()) object["updated"] = meta.updated;
    if (!meta.creator.isEmpty()) object["creator"] = meta.creator;
    if (!meta.coordinateSystem.isEmpty()) object["coordinateSystem"] = meta.coordinateSystem;
    object["summary"] = QJsonObject{{"nodeCount", document.nodes.size()},
                                     {"edgeCount", document.edges.size()},
                                     {"zoneCount", document.zones.size()},
                                     {"landmarkCount", document.landmarks.size()}};
    return object;
}

}  // namespace

QMap<QString, int> JsonMapDocument::nodeIndex() const {
    QMap<QString, int> result;
    for (int i = 0; i < nodes.size(); ++i) result.insert(nodes.at(i).id, i);
    return result;
}

const JsonNode* JsonMapDocument::node(const QString& id) const {
    for (const JsonNode& item : nodes) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

JsonNode* JsonMapDocument::node(const QString& id) {
    for (JsonNode& item : nodes) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

QString edgeIdText(const JsonEdgeId& id) {
    if (std::holds_alternative<qint64>(id)) return QString::number(std::get<qint64>(id));
    return std::get<QString>(id);
}

QString edgeIdKey(const JsonEdgeId& id) {
    if (std::holds_alternative<qint64>(id)) {
        return QStringLiteral("number:%1").arg(std::get<qint64>(id));
    }
    return QStringLiteral("string:%1").arg(std::get<QString>(id));
}

bool JsonMapCodec::decodeNode(const QJsonObject& object, JsonNode* node) {
    if (!node) return false;
    const QJsonObject position = object.value("position").toObject();
    const QJsonObject quaternion = object.value("quaternion").toObject();
    const double floor = object.value("floor").toDouble();
    if (!object.value("id").isString() || object.value("id").toString().isEmpty() ||
        !object.value("name").isString() || !object.value("position").isObject() ||
        !hasNumbers(position, {"x", "y", "z"}) ||
        !object.value("quaternion").isObject() ||
        !hasNumbers(quaternion, {"x", "y", "z", "w"}) ||
        !object.value("floor").isDouble() || std::floor(floor) != floor) return false;
    node->id = object.value("id").toString();
    node->name = object.value("name").toString();
    node->position = pointFromObject(position);
    node->quaternion = JsonQuaternion{quaternion.value("x").toDouble(),
                                      quaternion.value("y").toDouble(),
                                      quaternion.value("z").toDouble(),
                                      quaternion.value("w").toDouble(1.0)};
    node->floor = object.value("floor").toInt(1);
    node->extensions = extensionsOf(object, {"id", "name", "position", "quaternion", "floor"});
    return !node->id.isEmpty();
}

QJsonObject JsonMapCodec::encodeNode(const JsonNode& node) {
    QJsonObject object = node.extensions;
    object["id"] = node.id;
    object["name"] = node.name;
    object["position"] = pointObject(node.position);
    object["quaternion"] = QJsonObject{{"x", node.quaternion.x}, {"y", node.quaternion.y},
                                        {"z", node.quaternion.z}, {"w", node.quaternion.w}};
    object["floor"] = node.floor;
    return object;
}

bool JsonMapCodec::decodeEdge(const QJsonObject& object, JsonEdge* edge) {
    if (!edge) return false;
    const QJsonValue id = object.value("id");
    const bool integerId = id.isDouble() && std::floor(id.toDouble()) == id.toDouble() &&
                           id.toDouble() >= 0.0;
    if ((!integerId && (!id.isString() || id.toString().isEmpty())) ||
        !object.value("from").isString() || object.value("from").toString().isEmpty() ||
        !object.value("to").isString() || object.value("to").toString().isEmpty() ||
        !isStringArrayValue(object.value("type"), false) ||
        !object.value("maxSpeed").isDouble() || !object.value("direction").isString()) return false;
    if (object.contains("curve")) {
        if (!object.value("curve").isObject()) return false;
        const QJsonObject curve = object.value("curve").toObject();
        const QJsonArray points = curve.value("points").toArray();
        if (!curve.value("sampleDistance").isDouble() || points.size() != 2) return false;
        for (const QJsonValue& point : points) {
            if (!point.isObject() || !hasNumbers(point.toObject(), {"x", "y", "z"})) return false;
        }
    }
    edge->id = id.isString() ? JsonEdgeId(id.toString())
                             : JsonEdgeId(static_cast<qint64>(id.toDouble()));
    edge->from = object.value("from").toString();
    edge->to = object.value("to").toString();
    edge->name = object.value("name").toString();
    edge->types = stringList(object.value("type"));
    if (edge->types.isEmpty()) edge->types.push_back(QStringLiteral("standard"));
    edge->maxSpeed = object.value("maxSpeed").toDouble(1.0);
    edge->direction = object.value("direction").toString(QStringLiteral("ONE"));
    if (object.value("avoidance").isObject()) {
        const QJsonObject value = object.value("avoidance").toObject();
        JsonAvoidance avoidance;
        avoidance.enabled = value.value("enabled").toBool(true);
        avoidance.left = value.value("left").toDouble(0.3);
        avoidance.right = value.value("right").toDouble(0.3);
        avoidance.front = value.value("front").toDouble(1.0);
        avoidance.rear = value.value("rear").toDouble(0.5);
        avoidance.extensions = extensionsOf(value, {"enabled", "left", "right", "front", "rear"});
        edge->avoidance = avoidance;
    }
    if (object.contains("rotationAllowed")) edge->rotationAllowed = object.value("rotationAllowed").toBool();
    if (object.contains("maxAcceleration")) edge->maxAcceleration = object.value("maxAcceleration").toDouble();
    if (object.contains("maxDeceleration")) edge->maxDeceleration = object.value("maxDeceleration").toDouble();
    if (object.contains("maxLoad")) edge->maxLoad = object.value("maxLoad").toDouble();
    edge->allowedVehicles = stringList(object.value("allowedVehicles"));
    if (object.value("perception").isObject()) {
        const QJsonObject value = object.value("perception").toObject();
        JsonPerception perception;
        perception.name = value.value("name").toString(QStringLiteral("standard"));
        perception.disabledSensors = stringList(value.value("disabledSensors"));
        perception.extensions = extensionsOf(value, {"name", "disabledSensors"});
        edge->perception = perception;
    }
    if (object.value("curve").isObject()) {
        const QJsonObject value = object.value("curve").toObject();
        JsonCurve curve;
        curve.sampleDistance = value.value("sampleDistance").toDouble(0.1);
        for (const QJsonValue& point : value.value("points").toArray()) {
            if (point.isObject()) curve.controlPoints.push_back(pointFromObject(point.toObject()));
        }
        curve.extensions = extensionsOf(value, {"sampleDistance", "points"});
        edge->curve = curve;
    }
    edge->extensions = extensionsOf(object, {"id", "from", "to", "name", "type", "maxSpeed",
                                                   "direction", "avoidance", "rotationAllowed",
                                                   "maxAcceleration", "maxDeceleration", "curve",
                                                   "maxLoad", "allowedVehicles", "perception"});
    return !edge->from.isEmpty() && !edge->to.isEmpty();
}

QJsonObject JsonMapCodec::encodeEdge(const JsonEdge& edge) {
    QJsonObject object = edge.extensions;
    if (std::holds_alternative<qint64>(edge.id))
        object["id"] = static_cast<double>(std::get<qint64>(edge.id));
    else
        object["id"] = std::get<QString>(edge.id);
    object["from"] = edge.from;
    object["to"] = edge.to;
    object["name"] = edge.name;
    object["type"] = stringArray(edge.types);
    object["maxSpeed"] = edge.maxSpeed;
    object["direction"] = edge.direction;
    if (edge.avoidance) {
        QJsonObject value = edge.avoidance->extensions;
        value["enabled"] = edge.avoidance->enabled;
        value["left"] = edge.avoidance->left;
        value["right"] = edge.avoidance->right;
        value["front"] = edge.avoidance->front;
        value["rear"] = edge.avoidance->rear;
        object["avoidance"] = value;
    } else {
        object["avoidance"] = QJsonObject{{"enabled", true}, {"left", 0.3},
                                            {"right", 0.3}, {"front", 1.0}, {"rear", 0.5}};
    }
    object["rotationAllowed"] = edge.rotationAllowed ? *edge.rotationAllowed : false;
    if (edge.maxAcceleration) object["maxAcceleration"] = *edge.maxAcceleration;
    if (edge.maxDeceleration) object["maxDeceleration"] = *edge.maxDeceleration;
    if (edge.maxLoad) object["maxLoad"] = *edge.maxLoad;
    if (!edge.allowedVehicles.isEmpty()) object["allowedVehicles"] = stringArray(edge.allowedVehicles);
    if (edge.perception) {
        QJsonObject value = edge.perception->extensions;
        value["name"] = edge.perception->name;
        value["disabledSensors"] = stringArray(edge.perception->disabledSensors);
        object["perception"] = value;
    }
    if (edge.curve) {
        QJsonObject value = edge.curve->extensions;
        value["sampleDistance"] = edge.curve->sampleDistance;
        QJsonArray points;
        for (const JsonPoint& point : edge.curve->controlPoints) points.append(pointObject(point));
        value["points"] = points;
        object["curve"] = value;
    }
    return object;
}

bool JsonMapCodec::decodeBinding(const QJsonObject& object, JsonBinding* binding) {
    if (!binding) return false;
    if (!object.value("pointId").isString() || object.value("pointId").toString().isEmpty() ||
        !object.value("type").isString()) return false;
    binding->pointId = object.value("pointId").toString();
    binding->pointName = object.value("pointName").toString();
    binding->type = object.value("type").toString(QStringLiteral("ACTION"));
    const QVector<JsonActionRule> actionRules =
        actionRulesFromArray(object.value("actionRules").toArray());
    if (binding->type == QStringLiteral("PRE_POINT")) {
        JsonPrePointBinding value;
        value.boundCarports = stringList(object.value("boundCarports"));
        value.actionRules = actionRules;
        binding->payload = value;
    } else if (binding->type == QStringLiteral("CHARGE")) {
        JsonChargeBinding value;
        value.geometry = geometryFromObject(object.value("geometry"));
        value.chargerIp = object.value("chargerIp").toString();
        value.boundVehicleIps = stringList(object.value("boundVehicleIps"));
        value.boundVehicleNames = stringList(object.value("boundVehicleNames"));
        binding->payload = value;
    } else if (binding->type == QStringLiteral("STOP")) {
        JsonStopBinding value;
        value.boundVehicleIps = stringList(object.value("boundVehicleIps"));
        value.boundVehicleNames = stringList(object.value("boundVehicleNames"));
        binding->payload = value;
    } else if (binding->type == QStringLiteral("DETECT")) {
        JsonDetectBinding value;
        for (const QJsonValue& moduleValue : object.value("modules").toArray()) {
            const QJsonObject module = moduleValue.toObject();
            JsonDetectModule item;
            item.code = module.value("code").toString();
            item.type = module.value("type").toString();
            item.extensions = extensionsOf(module, {"code", "type"});
            value.modules.push_back(item);
        }
        value.enabled = object.value("enabled").toBool(true);
        value.actionType = object.value("actionType").toInt();
        value.actionMode = object.value("actionMode").toInt();
        binding->payload = value;
    } else if (binding->type == QStringLiteral("CONNECT")) {
        JsonConnectBinding value;
        for (const QJsonValue& moduleValue : object.value("modules").toArray()) {
            const QJsonObject module = moduleValue.toObject();
            JsonConnectModule item;
            item.code = module.value("code").toString();
            item.type = module.value("type").toString();
            item.geometry = geometryFromObject(module.value("geometry"));
            if (module.value("connectRole").isString() &&
                !module.value("connectRole").toString().isEmpty()) {
                item.connectRole = module.value("connectRole").toString();
            }
            for (const QJsonValue& actionValue : module.value("actions").toArray()) {
                if (actionValue.isObject()) item.actions.push_back(connectActionFromObject(actionValue.toObject()));
            }
            item.extensions = extensionsOf(module, {"code", "type", "geometry", "connectRole", "actions"});
            value.modules.push_back(item);
        }
        binding->payload = value;
    } else if (binding->type == QStringLiteral("WAIT")) {
        JsonWaitBinding value;
        value.walkRequest = object.value("walkRequest").toInt();
        binding->payload = value;
    } else if (binding->type == QStringLiteral("STOCK")) {
        JsonStockBinding value;
        value.geometry = geometryFromObject(object.value("geometry"));
        value.stockProperties = object.value("stockProperties").toObject();
        value.approachProfile = approachProfileFromStock(value.stockProperties);
        value.stockProperties.remove(QStringLiteral("approachProfile"));
        for (const QJsonValue& linkValue : object.value("linkedActions").toArray()) {
            const QJsonObject link = linkValue.toObject();
            JsonLinkedAction linked;
            linked.pointId = link.value("pointId").toString();
            linked.actionIndex = link.value("actionIndex").toInt();
            linked.bindingType = link.value("bindingType").toString();
            value.linkedActions.push_back(linked);
        }
        binding->payload = value;
    } else {
        JsonActionBinding value;
        value.actionRules = actionRules;
        binding->payload = value;
    }
    binding->extensions = extensionsOf(object, {"pointId", "pointName", "type", "actions",
                                                        "actionRules", "geometry",
                                                        "boundCarports", "chargerIp", "boundVehicleIps",
                                                        "boundVehicleNames", "modules", "enabled",
                                                        "actionType", "actionMode", "walkRequest",
                                                        "stockProperties", "linkedActions"});
    return !binding->pointId.isEmpty();
}

QJsonObject JsonMapCodec::encodeBinding(const JsonBinding& binding) {
    QJsonObject object = binding.extensions;
    for (const QString& key : {QStringLiteral("actions"), QStringLiteral("actionRules"),
                               QStringLiteral("actionType"), QStringLiteral("actionMode"),
                               QStringLiteral("passageWidth"), QStringLiteral("length"),
                               QStringLiteral("width"), QStringLiteral("height")}) {
        object.remove(key);
    }
    object["pointId"] = binding.pointId;
    object["pointName"] = binding.pointName;
    object["type"] = binding.type;
    if (const auto* value = std::get_if<JsonActionBinding>(&binding.payload)) {
        if (!value->actionRules.isEmpty()) object["actionRules"] = actionRulesToArray(value->actionRules);
    } else if (const auto* value = std::get_if<JsonPrePointBinding>(&binding.payload)) {
        if (!value->boundCarports.isEmpty()) object["boundCarports"] = stringArray(value->boundCarports);
        if (!value->actionRules.isEmpty()) object["actionRules"] = actionRulesToArray(value->actionRules);
    } else if (const auto* value = std::get_if<JsonChargeBinding>(&binding.payload)) {
        if (value->geometry) object["geometry"] = geometryToObject(*value->geometry);
        if (!value->chargerIp.isEmpty()) object["chargerIp"] = value->chargerIp;
        if (!value->boundVehicleIps.isEmpty()) object["boundVehicleIps"] = stringArray(value->boundVehicleIps);
        if (!value->boundVehicleNames.isEmpty()) object["boundVehicleNames"] = stringArray(value->boundVehicleNames);
    } else if (const auto* value = std::get_if<JsonStopBinding>(&binding.payload)) {
        if (!value->boundVehicleIps.isEmpty()) object["boundVehicleIps"] = stringArray(value->boundVehicleIps);
        if (!value->boundVehicleNames.isEmpty()) object["boundVehicleNames"] = stringArray(value->boundVehicleNames);
    } else if (const auto* value = std::get_if<JsonDetectBinding>(&binding.payload)) {
        QJsonArray modules;
        for (const JsonDetectModule& module : value->modules) {
            QJsonObject item = module.extensions;
            item["code"] = module.code;
            item["type"] = module.type;
            item.remove("geometry");
            modules.append(item);
        }
        object["modules"] = modules;
        object["enabled"] = value->enabled;
        object["actionType"] = value->actionType;
        object["actionMode"] = value->actionMode;
    } else if (const auto* value = std::get_if<JsonConnectBinding>(&binding.payload)) {
        QJsonArray modules;
        for (const JsonConnectModule& module : value->modules) {
            QJsonObject item = module.extensions;
            item["code"] = module.code;
            item["type"] = module.type;
            if (module.geometry) item["geometry"] = geometryToObject(*module.geometry);
            else item.remove("geometry");
            if (module.type == QStringLiteral("elevator") && module.connectRole &&
                !module.connectRole->isEmpty()) {
                item["connectRole"] = *module.connectRole;
            } else {
                item.remove("connectRole");
            }
            QJsonArray actions;
            for (const JsonConnectAction& action : module.actions)
                actions.append(connectActionToObject(action, module.type == QStringLiteral("elevator")));
            if (actions.isEmpty()) item.remove("actions");
            else item["actions"] = actions;
            modules.append(item);
        }
        object["modules"] = modules;
        object.remove("enabled");
        object.remove("actionType");
        object.remove("actionMode");
    } else if (const auto* value = std::get_if<JsonWaitBinding>(&binding.payload)) {
        object["walkRequest"] = value->walkRequest;
    } else if (const auto* value = std::get_if<JsonStockBinding>(&binding.payload)) {
        if (value->geometry) object["geometry"] = geometryToObject(*value->geometry);
        QJsonObject stock = value->stockProperties;
        stock.remove(QStringLiteral("length"));
        stock.remove(QStringLiteral("width"));
        stock.remove(QStringLiteral("height"));
        stock.remove(QStringLiteral("passageWidth"));
        if (value->approachProfile) stock["approachProfile"] = approachProfileToObject(*value->approachProfile);
        object["stockProperties"] = stock;
        QJsonArray links;
        for (const JsonLinkedAction& link : value->linkedActions) {
            QJsonObject item{{"pointId", link.pointId}, {"actionIndex", link.actionIndex}};
            if (!link.bindingType.isEmpty()) item["bindingType"] = link.bindingType;
            links.append(item);
        }
        if (!links.isEmpty()) object["linkedActions"] = links;
    }
    return object;
}

bool JsonMapCodec::decodeZone(const QJsonObject& object, JsonZone* zone) {
    if (!zone) return false;
    if (!object.value("id").isString() || object.value("id").toString().isEmpty() ||
        !object.value("name").isString() || !object.value("type").isString() ||
        !object.value("members").isArray()) return false;
    zone->id = object.value("id").toString();
    zone->name = object.value("name").toString();
    zone->type = object.value("type").toString(QStringLiteral("GENERIC"));
    for (const QJsonValue& memberValue : object.value("members").toArray()) {
        const QJsonObject value = memberValue.toObject();
        JsonZoneMember member;
        member.type = value.value("type").toString(QStringLiteral("node_group"));
        member.name = value.value("name").toString();
        member.id = value.value("id").toString();
        member.nodes = stringList(value.value("nodes"));
        member.properties = value.value("properties").toObject();
        member.extensions = extensionsOf(value, {"type", "name", "id", "nodes", "properties"});
        zone->members.push_back(member);
    }
    zone->subTypes = stringList(object.value("subTypes"));
    zone->properties = object.value("properties").toObject();
    zone->extensions = extensionsOf(object, {"id", "name", "type", "members", "subTypes", "properties"});
    return !zone->id.isEmpty();
}

QJsonObject JsonMapCodec::encodeZone(const JsonZone& zone) {
    QJsonObject object = zone.extensions;
    object["id"] = zone.id;
    object["name"] = zone.name;
    object["type"] = zone.type;
    QJsonArray members;
    for (const JsonZoneMember& member : zone.members) {
        QJsonObject value = member.extensions;
        value["type"] = member.type;
        if (!member.name.isEmpty()) value["name"] = member.name;
        value["nodes"] = stringArray(member.nodes);
        if (!member.properties.isEmpty()) value["properties"] = member.properties;
        members.append(value);
    }
    object["members"] = members;
    object["subTypes"] = stringArray(zone.subTypes);
    if (!zone.properties.isEmpty()) object["properties"] = zone.properties;
    return object;
}

bool JsonMapCodec::decodeLandmark(const QJsonObject& object, JsonLandmark* landmark) {
    if (!landmark) return false;
    if (!object.value("id").isString() || object.value("id").toString().isEmpty() ||
        !object.value("name").isString() || !object.value("type").isString() ||
        object.value("type").toString().isEmpty() || !object.value("nodeId").isString() ||
        object.value("nodeId").toString().isEmpty()) return false;
    landmark->id = object.value("id").toString();
    landmark->name = object.value("name").toString();
    landmark->type = object.value("type").toString();
    landmark->nodeId = object.value("nodeId").toString();
    landmark->zoneId = object.value("zoneId").toString();
    if (object.contains("height")) landmark->height = object.value("height").toDouble();
    if (object.contains("theta")) landmark->theta = object.value("theta").toDouble();
    landmark->properties = object.value("properties").toObject();
    landmark->extensions = extensionsOf(object, {"id", "name", "type", "nodeId", "zoneId",
                                                         "height", "theta", "properties"});
    return !landmark->id.isEmpty();
}

QJsonObject JsonMapCodec::encodeLandmark(const JsonLandmark& landmark) {
    QJsonObject object = landmark.extensions;
    object["id"] = landmark.id;
    object["name"] = landmark.name;
    object["type"] = landmark.type;
    object["nodeId"] = landmark.nodeId;
    if (!landmark.zoneId.isEmpty()) object["zoneId"] = landmark.zoneId;
    if (landmark.height) object["height"] = *landmark.height;
    if (landmark.theta) object["theta"] = *landmark.theta;
    if (!landmark.properties.isEmpty()) object["properties"] = landmark.properties;
    return object;
}

JsonMapDocument JsonMapCodec::decode(const JsonBundle& bundle) {
    JsonMapDocument document;
    document.meta = metaFromObject(bundle.roots.value("meta.json"));
    document.missingFiles = bundle.missingFiles;
    for (const QJsonValue& value : bundle.roots.value("nodes.json").value("nodes").toArray()) {
        JsonNode node;
        decodeNode(value.toObject(), &node);
        document.nodes.push_back(node);
    }
    for (const QJsonValue& value : bundle.roots.value("edges.json").value("edges").toArray()) {
        JsonEdge edge;
        decodeEdge(value.toObject(), &edge);
        document.edges.push_back(edge);
    }
    const QJsonArray bindings = bundle.roots.value("bindings.json").value("bindings").toArray();
    for (int i = 0; i < bindings.size(); ++i) {
        JsonBinding binding;
        decodeBinding(bindings.at(i).toObject(), &binding);
        binding.rowId = i < bundle.bindingRowIds.size() ? bundle.bindingRowIds.at(i) : QUuid::createUuid();
        document.bindings.push_back(binding);
    }
    for (const QJsonValue& value : bundle.roots.value("zones.json").value("zones").toArray()) {
        JsonZone zone;
        decodeZone(value.toObject(), &zone);
        document.zones.push_back(zone);
    }
    for (const QJsonValue& value : bundle.roots.value("landmarks.json").value("landmarks").toArray()) {
        JsonLandmark landmark;
        decodeLandmark(value.toObject(), &landmark);
        document.landmarks.push_back(landmark);
    }
    return document;
}

JsonBundle JsonMapCodec::encode(const JsonMapDocument& document) {
    JsonBundle bundle;
    bundle.missingFiles = document.missingFiles;
    bundle.roots["meta.json"] = metaToObject(document.meta, document);
    QJsonArray nodes;
    for (const JsonNode& node : document.nodes) nodes.append(encodeNode(node));
    bundle.roots["nodes.json"] = QJsonObject{{"nodes", nodes}};
    QJsonArray edges;
    for (const JsonEdge& edge : document.edges) edges.append(encodeEdge(edge));
    bundle.roots["edges.json"] = QJsonObject{{"edges", edges}};
    QJsonArray bindings;
    for (const JsonBinding& binding : document.bindings) {
        bindings.append(encodeBinding(binding));
        bundle.bindingRowIds.push_back(binding.rowId.isNull() ? QUuid::createUuid() : binding.rowId);
    }
    bundle.roots["bindings.json"] = QJsonObject{{"bindings", bindings}};
    QJsonArray zones;
    for (const JsonZone& zone : document.zones) zones.append(encodeZone(zone));
    bundle.roots["zones.json"] = QJsonObject{{"zones", zones}};
    QJsonArray landmarks;
    for (const JsonLandmark& landmark : document.landmarks) landmarks.append(encodeLandmark(landmark));
    bundle.roots["landmarks.json"] = QJsonObject{{"landmarks", landmarks}};
    return bundle;
}

LinkedActionRemapResult remapLinkedActionIndices(
    const QJsonObject& stockBinding, const QString& actionPointId,
    const QString& bindingType, bool legacyApplies,
    const QVector<int>& oldToNewIndex) {
    LinkedActionRemapResult result;
    result.object = stockBinding;
    const QJsonArray links = stockBinding.value(QStringLiteral("linkedActions")).toArray();
    if (links.isEmpty() || actionPointId.isEmpty()) return result;

    QJsonArray updatedLinks;
    bool touched = false;
    for (const QJsonValue& value : links) {
        QJsonObject link = value.toObject();
        const bool targetsPoint = link.value(QStringLiteral("pointId")).toString() == actionPointId;
        if (!targetsPoint) {
            updatedLinks.append(link);
            continue;
        }
        // 标注了类型的引用只跟随同类型绑定；未标注的旧引用仅在
        // 该点只有一条动作类绑定（legacyApplies）时才参与重映射。
        const QString linkType = link.value(QStringLiteral("bindingType")).toString();
        const bool typeMatches = linkType.isEmpty() ? legacyApplies : linkType == bindingType;
        if (!typeMatches) {
            updatedLinks.append(link);
            continue;
        }
        const QJsonValue rawIndex = link.value(QStringLiteral("actionIndex"));
        // 非数字（脏数据）不参与重映射，保持原样交给 schema 校验报错。
        if (!rawIndex.isDouble()) {
            updatedLinks.append(link);
            continue;
        }
        const int oldIndex = rawIndex.toInt();
        const bool known = oldIndex >= 0 && oldIndex < oldToNewIndex.size();
        if (!known) {
            updatedLinks.append(link);
            continue;
        }
        const int newIndex = oldToNewIndex.at(oldIndex);
        if (newIndex < 0) {
            result.removed.append(linkType.isEmpty()
                ? QStringLiteral("%1#%2").arg(actionPointId).arg(oldIndex)
                : QStringLiteral("%1#%2（%3）").arg(actionPointId).arg(oldIndex).arg(linkType));
            touched = true;
            continue;
        }
        if (newIndex != oldIndex) {
            link[QStringLiteral("actionIndex")] = newIndex;
            ++result.updated;
            touched = true;
        }
        updatedLinks.append(link);
    }
    if (touched) result.object[QStringLiteral("linkedActions")] = updatedLinks;
    return result;
}

}  // namespace jsonv2
}  // namespace forklift_nav
