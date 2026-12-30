#include "forklift_nav_deploy/json/json_map_service.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/utils/station_transform.h"

#include <algorithm>
#include <cmath>

#include <QJsonArray>

namespace forklift_nav {
namespace jsonv2 {

namespace {

bool removeZones(JsonMapDocument& document, const QSet<QString>& zoneIds) {
    const int before = document.zones.size();
    document.zones.erase(
        std::remove_if(document.zones.begin(), document.zones.end(),
                       [&zoneIds](const JsonZone& zone) { return zoneIds.contains(zone.id); }),
        document.zones.end());
    if (document.zones.size() == before) return false;
    for (JsonLandmark& landmark : document.landmarks) {
        if (zoneIds.contains(landmark.zoneId)) landmark.zoneId.clear();
    }
    return true;
}

void removeEmptyZones(JsonMapDocument& document, const QSet<QString>& affectedZoneIds) {
    QSet<QString> emptyZoneIds;
    for (JsonZone& zone : document.zones) {
        if (!affectedZoneIds.contains(zone.id)) continue;
        zone.members.erase(
            std::remove_if(zone.members.begin(), zone.members.end(),
                           [](const JsonZoneMember& member) {
                               return member.type == QStringLiteral("node_group") &&
                                      member.nodes.isEmpty();
                           }),
            zone.members.end());
        if (std::none_of(zone.members.begin(), zone.members.end(),
                         [](const JsonZoneMember& member) { return !member.nodes.isEmpty(); })) {
            emptyZoneIds.insert(zone.id);
        }
    }
    removeZones(document, emptyZoneIds);
}

QString diagnosticKey(const Diagnostic& diagnostic) {
    return diagnostic.file + QLatin1Char('\n') + diagnostic.path + QLatin1Char('\n') + diagnostic.message;
}

QJsonObject defaultStockGeometry() {
    return QJsonObject{
        {QStringLiteral("shape"), QStringLiteral("box")},
        {QStringLiteral("size"), QJsonObject{{QStringLiteral("x"), 1.0},
                                               {QStringLiteral("y"), 1.0},
                                               {QStringLiteral("z"), 1.0}}},
        {QStringLiteral("pose"), QJsonObject{
            {QStringLiteral("position"), QJsonObject{{QStringLiteral("x"), 0.0},
                                                        {QStringLiteral("y"), 0.0},
                                                        {QStringLiteral("z"), 0.0}}},
            {QStringLiteral("yaw"), 0.0}}}};
}

// Edge topology diagnostics carry the edge array index in their path. When an edit
// merges two edges the indices shift, so an untouched pre-existing error would look
// new. Edge edits validate topology separately with edge keys and pass
// ignoreEdgeTopologyDiagnostics to skip these index-addressed diagnostics.
bool isEdgeTopologyDiagnostic(const Diagnostic& diagnostic) {
    if (diagnostic.file != QStringLiteral("edges.json")) return false;
    const QString& path = diagnostic.path;
    if (!path.startsWith(QStringLiteral("/edges/"))) return false;
    return diagnostic.message == QStringLiteral("同一方向只能存在一条单向路径") ||
           diagnostic.message == QStringLiteral("双向路径不能与同端点的其他路径并存");
}

bool introducesNewErrors(const JsonMapWorkspace& workspace, const JsonBundle& candidate,
                         QString* errorMessage,
                         bool ignoreEdgeTopologyDiagnostics = false) {
    QSet<QString> existing;
    for (const Diagnostic& diagnostic : workspace.diagnostics()) {
        if (diagnostic.severity == DiagnosticSeverity::Error)
            existing.insert(diagnosticKey(diagnostic));
    }
    for (const Diagnostic& diagnostic : JsonMapValidator::validate(candidate)) {
        if (diagnostic.severity != DiagnosticSeverity::Error ||
            existing.contains(diagnosticKey(diagnostic))) continue;
        if (ignoreEdgeTopologyDiagnostics && isEdgeTopologyDiagnostic(diagnostic)) continue;
        if (errorMessage) {
            *errorMessage = QStringLiteral("%1%2：%3")
                                .arg(diagnostic.file, diagnostic.path, diagnostic.message);
        }
        return true;
    }
    return false;
}

QString routeKey(const QString& first, const QString& second) {
    return first < second ? first + QLatin1Char('\n') + second
                          : second + QLatin1Char('\n') + first;
}

QString edgePathText(const JsonEdge& edge) {
    return QStringLiteral("%1 -> %2").arg(edge.from, edge.to);
}

QString edgeDetailText(const JsonEdge& edge) {
    return QStringLiteral("ID %1（%2，%3）")
        .arg(edgeIdText(edge.id), edgePathText(edge), edge.direction);
}

QVector<JsonEdgeConflict> collectEdgeConflicts(const JsonMapDocument& document) {
    QMap<QString, QVector<int>> routes;
    for (int index = 0; index < document.edges.size(); ++index) {
        const JsonEdge& edge = document.edges.at(index);
        if (edge.from.isEmpty() || edge.to.isEmpty() || edge.from == edge.to) continue;
        routes[routeKey(edge.from, edge.to)].push_back(index);
    }

    QVector<JsonEdgeConflict> conflicts;
    for (auto it = routes.cbegin(); it != routes.cend(); ++it) {
        const QVector<int>& indices = it.value();
        QVector<const JsonEdge*> edges;
        edges.reserve(indices.size());
        for (int index : indices) edges.push_back(&document.edges.at(index));

        int bothCount = 0;
        QMap<QString, QVector<int>> oneGroups;
        for (int index : indices) {
            const JsonEdge& edge = document.edges.at(index);
            if (edge.direction == QStringLiteral("BOTH"))
                ++bothCount;
            else if (edge.direction == QStringLiteral("ONE"))
                oneGroups[edgePathText(edge)].push_back(index);
        }
        if (bothCount > 0 && indices.size() != 1) {
            JsonEdgeConflict conflict;
            conflict.key = QStringLiteral("both:") +
                           QString(it.key()).replace(QLatin1Char('\n'), QLatin1Char('|'));
            conflict.message = QStringLiteral("%1 ↔ %2 存在 %3 条路径，且包含双向路径")
                                   .arg(edges.first()->from, edges.first()->to)
                                   .arg(indices.size());
            conflict.edgeIndices = indices;
            conflict.bidirectional = true;
            conflicts.push_back(conflict);
        }
        for (auto group = oneGroups.cbegin(); group != oneGroups.cend(); ++group) {
            if (group.value().size() < 2) continue;
            JsonEdgeConflict conflict;
            conflict.key = QStringLiteral("one:") +
                           QString(group.key()).replace(QLatin1Char('\n'), QLatin1Char('|'));
            conflict.message = QStringLiteral("%1 存在 %2 条同方向单向路径")
                                   .arg(group.key())
                                   .arg(group.value().size());
            conflict.edgeIndices = group.value();
            conflicts.push_back(conflict);
        }
    }
    return conflicts;
}

QString formatEdgeTopologyError(const JsonMapDocument& document,
                                const QVector<JsonEdgeConflict>& conflicts) {
    constexpr int kMaxReportedProblems = 10;
    if (conflicts.isEmpty()) return QString();

    bool hasBothConflict = false;
    QStringList problems;
    for (int i = 0; i < conflicts.size() && problems.size() < kMaxReportedProblems; ++i) {
        const JsonEdgeConflict& conflict = conflicts.at(i);
        if (conflict.bidirectional) hasBothConflict = true;
        QStringList lines{QStringLiteral("%1. %2").arg(problems.size() + 1).arg(conflict.message)};
        for (int index : conflict.edgeIndices) {
            if (index < 0 || index >= document.edges.size()) continue;
            lines.push_back(QStringLiteral("   - %1").arg(edgeDetailText(document.edges.at(index))));
        }
        problems.push_back(lines.join(QLatin1Char('\n')));
    }

    const QString header = hasBothConflict
        ? QStringLiteral("双向路径不能与同端点的其他路径并存")
        : QStringLiteral("同一方向只能存在一条单向路径");
    QString summary = QStringLiteral("%1（共 %2 处）：\n%3")
                          .arg(header)
                          .arg(conflicts.size())
                          .arg(problems.join(QStringLiteral("\n")));
    if (conflicts.size() > problems.size())
        summary += QStringLiteral("\n…另有 %1 处重复路径未列出。").arg(conflicts.size() - problems.size());
    summary += QStringLiteral("\n请删除或合并这些重复路径后重试。");
    return summary;
}

// Absolute topology check for the whole document.
QString edgeTopologyError(const JsonMapDocument& document) {
    return formatEdgeTopologyError(document, collectEdgeConflicts(document));
}

// Only reports conflicts that the current edit introduced. Conflicts that already
// existed in the unedited document stay visible in diagnostics but no longer block
// unrelated edits.
QString newEdgeTopologyError(const QVector<JsonEdgeConflict>& baseline,
                             const JsonMapDocument& after) {
    QSet<QString> existingKeys;
    for (const JsonEdgeConflict& conflict : baseline) existingKeys.insert(conflict.key);

    QVector<JsonEdgeConflict> introduced;
    for (const JsonEdgeConflict& conflict : collectEdgeConflicts(after)) {
        if (!existingKeys.contains(conflict.key)) introduced.push_back(conflict);
    }
    return formatEdgeTopologyError(after, introduced);
}

JsonEdge reverseEdge(const JsonEdge& edge, const JsonEdgeId& id) {
    JsonEdge reverse = edge;
    reverse.id = id;
    std::swap(reverse.from, reverse.to);
    reverse.direction = QStringLiteral("ONE");
    if (reverse.curve)
        std::reverse(reverse.curve->controlPoints.begin(), reverse.curve->controlPoints.end());
    return reverse;
}

JsonEdgeId nextAvailableEdgeId(const JsonMapDocument& document) {
    QSet<qint64> used;
    qint64 maximum = -1;
    for (const JsonEdge& edge : document.edges) {
        if (!std::holds_alternative<qint64>(edge.id)) continue;
        const qint64 value = std::get<qint64>(edge.id);
        used.insert(value);
        maximum = std::max(maximum, value);
    }
    do { ++maximum; } while (used.contains(maximum));
    return maximum;
}

int edgeIndexForId(const JsonMapDocument& document, const JsonEdgeId& id) {
    for (int index = 0; index < document.edges.size(); ++index) {
        if (document.edges.at(index).id == id) return index;
    }
    return -1;
}

bool applyEdgePatch(QJsonObject* target, const JsonEdgePatch& patch,
                    QString* errorMessage) {
    if (!target) return false;
    static const QSet<QString> kEditableFields{
        QStringLiteral("name"), QStringLiteral("type"), QStringLiteral("maxSpeed"),
        QStringLiteral("direction"),
        QStringLiteral("rotationAllowed"), QStringLiteral("maxAcceleration"),
        QStringLiteral("maxDeceleration"), QStringLiteral("maxLoad"),
        QStringLiteral("allowedVehicles"), QStringLiteral("avoidance"),
        QStringLiteral("perception")};

    for (auto it = patch.fields.cbegin(); it != patch.fields.cend(); ++it) {
        const QString& key = it.key();
        const JsonEdgePatchField& field = it.value();
        if (field.operation == JsonEdgePatchOperation::Keep) continue;
        if (!kEditableFields.contains(key)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("批量编辑不允许修改路径拓扑字段：%1").arg(key);
            return false;
        }
        if (field.operation == JsonEdgePatchOperation::Remove) {
            target->remove(key);
        } else if (field.operation == JsonEdgePatchOperation::Set) {
            (*target)[key] = field.value;
        }
    }
    return true;
}

EdgeEditResult replaceEdgeInDocument(JsonMapDocument* document, int edgeIndex,
                                     const QJsonObject& object,
                                     EdgeMergeAttributeSource mergeSource) {
    EdgeEditResult result;
    if (!document || edgeIndex < 0 || edgeIndex >= document->edges.size()) {
        result.message = QStringLiteral("路径不存在或当前地图不可编辑。");
        return result;
    }

    JsonEdge edited;
    if (!JsonMapCodec::decodeEdge(object, &edited)) {
        result.message = QStringLiteral("路径缺少协议必填字段，或字段类型不符合 schema_v2。");
        return result;
    }
    const JsonEdge before = document->edges.at(edgeIndex);
    if (edited.id != before.id) {
        result.message = QStringLiteral("路径 ID 不可在属性编辑器中修改。");
        return result;
    }
    if (edited.direction != QStringLiteral("ONE") && edited.direction != QStringLiteral("BOTH")) {
        result.message = QStringLiteral("方向只能是 ONE 或 BOTH。");
        return result;
    }

    result.primaryIndex = edgeIndex;
    if (before.direction == QStringLiteral("BOTH") && edited.direction == QStringLiteral("ONE")) {
        if (edited.from != before.from || edited.to != before.to) {
            result.message = QStringLiteral("拆分双向路径时不能同时修改起点或终点。");
            return result;
        }
        document->edges[edgeIndex] = edited;
        document->edges.push_back(reverseEdge(before, nextAvailableEdgeId(*document)));
        result.secondaryIndex = document->edges.size() - 1;
        result.topologyChanged = true;
    } else if (before.direction == QStringLiteral("ONE") && edited.direction == QStringLiteral("BOTH")) {
        int oppositeIndex = -1;
        for (int index = 0; index < document->edges.size(); ++index) {
            if (index == edgeIndex) continue;
            const JsonEdge& candidate = document->edges.at(index);
            if (candidate.direction == QStringLiteral("ONE") &&
                candidate.from == edited.to && candidate.to == edited.from) {
                oppositeIndex = index;
                break;
            }
        }
        if (oppositeIndex >= 0 && mergeSource == EdgeMergeAttributeSource::RequireSelection) {
            result.status = EdgeEditStatus::MergeRequired;
            result.secondaryIndex = oppositeIndex;
            result.message = QStringLiteral("反方向单向路径已存在；请选择合并后保留哪一侧属性。");
            return result;
        }
        if (oppositeIndex >= 0) {
            JsonEdge merged = mergeSource == EdgeMergeAttributeSource::OppositeEdge
                ? reverseEdge(document->edges.at(oppositeIndex), before.id) : edited;
            merged.id = before.id;
            merged.from = edited.from;
            merged.to = edited.to;
            merged.direction = QStringLiteral("BOTH");
            document->edges[edgeIndex] = merged;
            document->edges.removeAt(oppositeIndex);
            if (oppositeIndex < edgeIndex) --result.primaryIndex;
            result.topologyChanged = true;
        } else {
            document->edges[edgeIndex] = edited;
            result.topologyChanged = true;
        }
    } else {
        document->edges[edgeIndex] = edited;
        result.topologyChanged = before.direction != edited.direction ||
                                 before.from != edited.from || before.to != edited.to;
    }

    result.primaryId = document->edges.at(result.primaryIndex).id;
    if (result.secondaryIndex >= 0 && result.secondaryIndex < document->edges.size()) {
        result.secondaryId = document->edges.at(result.secondaryIndex).id;
    }
    result.status = EdgeEditStatus::Applied;
    return result;
}

struct EdgeCreationMatch {
    int reusableIndex = -1;
    bool covered = false;
};

EdgeCreationMatch matchEdgeCreation(const JsonMapDocument& document, const QString& from,
                                   const QString& to, const QString& direction) {
    int sameDirection = -1;
    int reverseDirection = -1;
    int bidirectional = -1;
    for (int index = 0; index < document.edges.size(); ++index) {
        const JsonEdge& edge = document.edges.at(index);
        const bool same = edge.from == from && edge.to == to;
        const bool reverse = edge.from == to && edge.to == from;
        if (!same && !reverse) continue;
        if (edge.direction == QStringLiteral("BOTH")) bidirectional = index;
        else if (same) sameDirection = index;
        else reverseDirection = index;
    }
    if (direction == QStringLiteral("ONE"))
        return {-1, bidirectional >= 0 || sameDirection >= 0};
    return {sameDirection >= 0 ? sameDirection : reverseDirection,
            bidirectional >= 0 || (sameDirection >= 0 && reverseDirection >= 0)};
}

bool hasDirectedEdge(const JsonMapDocument& document, const QString& from, const QString& to) {
    for (const JsonEdge& edge : document.edges) {
        if (edge.direction == QStringLiteral("ONE") && edge.from == from && edge.to == to) return true;
        if (edge.direction == QStringLiteral("BOTH") &&
            ((edge.from == from && edge.to == to) || (edge.from == to && edge.to == from))) return true;
    }
    return false;
}

QStringList incomingNodes(const JsonMapDocument& document, const QString& nodeId) {
    QSet<QString> nodes;
    for (const JsonEdge& edge : document.edges) {
        if (edge.direction == QStringLiteral("ONE") && edge.to == nodeId) nodes.insert(edge.from);
        if (edge.direction == QStringLiteral("BOTH")) {
            if (edge.from == nodeId) nodes.insert(edge.to);
            if (edge.to == nodeId) nodes.insert(edge.from);
        }
    }
    QStringList result = nodes.values();
    std::sort(result.begin(), result.end());
    return result;
}

QStringList outgoingNodes(const JsonMapDocument& document, const QString& nodeId) {
    QSet<QString> nodes;
    for (const JsonEdge& edge : document.edges) {
        if (edge.direction == QStringLiteral("ONE") && edge.from == nodeId) nodes.insert(edge.to);
        if (edge.direction == QStringLiteral("BOTH")) {
            if (edge.from == nodeId) nodes.insert(edge.to);
            if (edge.to == nodeId) nodes.insert(edge.from);
        }
    }
    QStringList result = nodes.values();
    std::sort(result.begin(), result.end());
    return result;
}

JsonConnectAction connectAction(const QString& name, const QString& from = QString(),
                                const QString& to = QString()) {
    JsonConnectAction result;
    result.action = name;
    if (!from.isEmpty()) result.fromNodeId = from;
    if (!to.isEmpty()) result.toNodeId = to;
    result.waitMode = QStringLiteral("feedback");
    result.waitSec = 0.0;
    result.timeoutSec = 36000.0;
    result.maintainMode = QStringLiteral("once");
    result.maintainPeriodSec = 0.0;
    return result;
}

JsonConnectAction elevatorConnectAction(const QString& name,
                                        const QString& from = QString(),
                                        const QString& to = QString()) {
    JsonConnectAction result = connectAction(name, from, to);
    // Leaving the elevator is complete only after the elevator feedback arrives;
    // do not add a fixed delay to the generated deployment.
    result.waitMode = QStringLiteral("feedback");
    result.waitSec = 0.0;
    result.timeoutSec = 36000.0;
    result.maintainMode = QStringLiteral("continuous");
    result.maintainPeriodSec = 0.5;
    return result;
}

QString connectActionKey(const JsonConnectAction& action) {
    return action.action + QLatin1Char('\n') + action.fromNodeId.value_or(QString()) +
           QLatin1Char('\n') + action.toNodeId.value_or(QString());
}

JsonConnectBinding* connectBinding(JsonMapDocument* document, const QString& nodeId) {
    for (JsonBinding& binding : document->bindings) {
        if (binding.pointId != nodeId || binding.type != QStringLiteral("CONNECT")) continue;
        return std::get_if<JsonConnectBinding>(&binding.payload);
    }
    const JsonNode* node = document->node(nodeId);
    if (!node) return nullptr;
    JsonBinding binding;
    binding.rowId = QUuid::createUuid();
    binding.pointId = nodeId;
    binding.pointName = node->name;
    binding.type = QStringLiteral("CONNECT");
    binding.payload = JsonConnectBinding();
    document->bindings.push_back(binding);
    return std::get_if<JsonConnectBinding>(&document->bindings.back().payload);
}

void replaceConnectModule(JsonConnectBinding* binding, const QString& code, const QString& type,
                          const QVector<JsonConnectAction>& actions,
                          const std::optional<QString>& role = std::nullopt) {
    if (!binding) return;
    for (JsonConnectModule& module : binding->modules) {
        if (module.code != code || module.type != type) continue;
        QSet<QString> previousAutoActions;
        for (const QJsonValue& value : module.extensions.value(QStringLiteral("autoDeployActions")).toArray())
            previousAutoActions.insert(value.toString());
        QVector<JsonConnectAction> retained;
        for (const JsonConnectAction& action : module.actions) {
            if (!previousAutoActions.contains(connectActionKey(action))) retained.push_back(action);
        }
        for (const JsonConnectAction& action : actions) retained.push_back(action);
        module.actions = retained;
        QJsonArray autoActions;
        for (const JsonConnectAction& action : actions) autoActions.append(connectActionKey(action));
        module.extensions[QStringLiteral("autoDeployActions")] = autoActions;
        if (type == QStringLiteral("elevator")) module.connectRole = role;
        return;
    }
    JsonConnectModule module;
    module.code = code;
    module.type = type;
    module.actions = actions;
    QJsonArray autoActions;
    for (const JsonConnectAction& action : actions) autoActions.append(connectActionKey(action));
    module.extensions[QStringLiteral("autoDeployActions")] = autoActions;
    if (type == QStringLiteral("elevator")) module.connectRole = role;
    binding->modules.push_back(module);
}

}  // namespace

JsonMapService::JsonMapService(JsonMapWorkspace* workspace, QObject* parent)
    : QObject(parent), workspace_(workspace) {
    if (workspace_) {
        connect(workspace_, &JsonMapWorkspace::changed, this, &JsonMapService::refresh);
        refresh();
    }
}

void JsonMapService::refresh() {
    if (!workspace_) return;
    document_ = workspace_->document();
    emit documentChanged();
}

bool JsonMapService::writable() const {
    return workspace_ && workspace_->hasDocument();
}

QString JsonMapService::nextNodeId() const {
    QSet<QString> used;
    int maxNumber = 0;
    for (const JsonNode& node : document_.nodes) {
        used.insert(node.id);
        if (node.id.startsWith(QLatin1Char('N'))) {
            bool ok = false;
            const int number = node.id.mid(1).toInt(&ok);
            if (ok) maxNumber = std::max(maxNumber, number);
        }
    }
    QString candidate;
    do {
        candidate = QStringLiteral("N%1").arg(++maxNumber, 3, 10, QLatin1Char('0'));
    } while (used.contains(candidate));
    return candidate;
}

JsonEdgeId JsonMapService::nextEdgeId() const {
    return nextAvailableEdgeId(document_);
}

QString JsonMapService::nodeAt(const QPointF& world, int floor, double tolerance) const {
    QString nearest;
    double nearestDistance = tolerance;
    for (const JsonNode& node : document_.nodes) {
        if (node.floor != floor) continue;
        const double dx = node.position.x - world.x();
        const double dy = node.position.y - world.y();
        const double distance = std::sqrt(dx * dx + dy * dy);
        if (distance <= nearestDistance) {
            nearestDistance = distance;
            nearest = node.id;
        }
    }
    return nearest;
}

QVector<StockPrePointCandidate> JsonMapService::stockPrePointCandidates(
    const QString& stockNodeId) const {
    QVector<StockPrePointCandidate> candidates;
    if (!document_.node(stockNodeId)) return candidates;

    bool isStock = false;
    for (const JsonBinding& binding : document_.bindings) {
        if (binding.pointId == stockNodeId && binding.type == QStringLiteral("STOCK")) {
            isStock = true;
            break;
        }
    }
    if (!isStock) return candidates;

    QMap<QString, int> candidateIndex;
    for (int edgeIndex = 0; edgeIndex < document_.edges.size(); ++edgeIndex) {
        const JsonEdge& edge = document_.edges.at(edgeIndex);
        QString candidateId;
        if (edge.direction == QStringLiteral("ONE")) {
            if (edge.to == stockNodeId && edge.from != stockNodeId) candidateId = edge.from;
        } else if (edge.direction == QStringLiteral("BOTH")) {
            if (edge.to == stockNodeId && edge.from != stockNodeId) candidateId = edge.from;
            else if (edge.from == stockNodeId && edge.to != stockNodeId) candidateId = edge.to;
        }
        if (candidateId.isEmpty()) continue;

        const int existing = candidateIndex.value(candidateId, -1);
        if (existing < 0) {
            candidateIndex.insert(candidateId, candidates.size());
            StockPrePointCandidate candidate;
            candidate.nodeId = candidateId;
            candidate.edgeIndices.push_back(edgeIndex);
            candidates.push_back(candidate);
        } else {
            candidates[existing].edgeIndices.push_back(edgeIndex);
        }
    }
    return candidates;
}

bool JsonMapService::alignPrePointToStockYaw(const QString& stockNodeId,
                                             const QString& prePointNodeId,
                                             QString* errorMessage) {
    auto fail = [errorMessage](const QString& message) {
        if (errorMessage) *errorMessage = message;
        return false;
    };
    if (!writable()) return fail(QStringLiteral("当前地图不可编辑。"));

    const JsonNode* stock = document_.node(stockNodeId);
    const JsonNode* prePoint = document_.node(prePointNodeId);
    if (!stock || !prePoint)
        return fail(QStringLiteral("库位或进库前点不存在。"));

    const QVector<StockPrePointCandidate> candidates = stockPrePointCandidates(stockNodeId);
    const StockPrePointCandidate* selected = nullptr;
    for (const StockPrePointCandidate& candidate : candidates) {
        if (candidate.nodeId == prePointNodeId) {
            selected = &candidate;
            break;
        }
    }
    if (!selected)
        return fail(QStringLiteral("所选点不是该库位可进入方向的相邻点。"));
    for (const int edgeIndex : selected->edgeIndices) {
        if (edgeIndex >= 0 && edgeIndex < document_.edges.size() &&
            document_.edges.at(edgeIndex).curve) {
            return fail(QStringLiteral("前置点与库位之间包含贝塞尔曲线，请先改为直线路径。"));
        }
    }

    const JsonQuaternion& quaternion = stock->quaternion;
    const double normSquared = quaternion.x * quaternion.x + quaternion.y * quaternion.y +
                               quaternion.z * quaternion.z + quaternion.w * quaternion.w;
    if (!std::isfinite(normSquared) || normSquared < 1e-12)
        return fail(QStringLiteral("库位节点四元数无效，无法计算 yaw。"));
    const double norm = std::sqrt(normSquared);
    const double qx = quaternion.x / norm;
    const double qy = quaternion.y / norm;
    const double qz = quaternion.z / norm;
    const double qw = quaternion.w / norm;
    const double yaw = std::atan2(2.0 * (qw * qz + qx * qy),
                                  1.0 - 2.0 * (qy * qy + qz * qz));
    const double ux = std::cos(yaw);
    const double uy = std::sin(yaw);
    const double dx = prePoint->position.x - stock->position.x;
    const double dy = prePoint->position.y - stock->position.y;
    const double projectedDistance = dx * ux + dy * uy;
    if (!std::isfinite(projectedDistance) || projectedDistance <= 1e-6)
        return fail(QStringLiteral("前置点位于库位 yaw 反方向或投影距离为零，无法调整。"));

    const double newX = stock->position.x + projectedDistance * ux;
    const double newY = stock->position.y + projectedDistance * uy;
    if (std::hypot(newX - prePoint->position.x, newY - prePoint->position.y) <= 1e-9)
        return fail(QStringLiteral("前置点已经位于库位 yaw 直线延伸段。"));

    JsonMapDocument next = document_;
    JsonNode* moved = next.node(prePointNodeId);
    if (!moved) return fail(QStringLiteral("进库前点不存在。"));
    moved->position.x = newX;
    moved->position.y = newY;
    workspace_->replaceNodeTransforms(next, QStringList{prePointNodeId},
                                      QStringLiteral("按库位 yaw 调整进库前点"));
    return true;
}

void JsonMapService::applyDocument(const JsonMapDocument& document, const QString& commandText,
                                   const QString& mergeKey) {
    if (!writable()) return;
    workspace_->replaceDocument(document, commandText, mergeKey);
}

void JsonMapService::commitPreviewNodeTransforms(const QStringList& nodeIds,
                                                 const QString& commandText,
                                                 const QString& mergeKey) {
    if (!writable()) return;
    workspace_->replaceNodeTransforms(document_, nodeIds, commandText, mergeKey);
}

void JsonMapService::commitPreviewEdge(int edgeIndex, const QString& commandText,
                                       const QString& mergeKey) {
    if (!writable() || edgeIndex < 0 || edgeIndex >= document_.edges.size()) return;
    workspace_->replaceEdge(edgeIndex, document_.edges.at(edgeIndex), commandText, mergeKey);
}

bool JsonMapService::previewEdge(int edgeIndex, const JsonEdge& edge) {
    if (!writable() || edgeIndex < 0 || edgeIndex > document_.edges.size()) return false;
    if (edgeIndex == document_.edges.size()) document_.edges.push_back(edge);
    else document_.edges[edgeIndex] = edge;
    emit previewEdgeChanged(edgeIndex);
    return true;
}

void JsonMapService::previewDocument(const JsonMapDocument& document) {
    if (!writable()) return;
    document_ = document;
    emit previewDocumentChanged();
}

bool JsonMapService::addNode(int floor, const JsonPoint& position, QString* createdId) {
    return addNode(floor, position, JsonQuaternion(), createdId);
}

bool JsonMapService::addNode(int floor, const JsonPoint& position,
                             const JsonQuaternion& quaternion, QString* createdId) {
    QStringList ids;
    const bool added = addNodes(floor, QVector<JsonPoint>{position},
                                QVector<JsonQuaternion>{quaternion}, &ids);
    if (added && createdId && !ids.isEmpty()) *createdId = ids.front();
    return added;
}

bool JsonMapService::addNodes(int floor, const QVector<JsonPoint>& positions,
                              const QVector<JsonQuaternion>& quaternions,
                              QStringList* createdIds) {
    if (!writable()) return false;
    if (positions.isEmpty() || (!quaternions.isEmpty() && quaternions.size() != positions.size())) {
        return false;
    }
    JsonMapDocument next = document_;
    QSet<QString> used;
    int maximum = 0;
    for (const JsonNode& node : next.nodes) {
        used.insert(node.id);
        if (!node.id.startsWith(QLatin1Char('N'))) continue;
        bool ok = false;
        const int number = node.id.mid(1).toInt(&ok);
        if (ok) maximum = std::max(maximum, number);
    }
    QStringList ids;
    for (int i = 0; i < positions.size(); ++i) {
        QString id;
        do { id = QStringLiteral("N%1").arg(++maximum, 3, 10, QLatin1Char('0')); }
        while (used.contains(id));
        used.insert(id);
        JsonNode node;
        node.id = id;
        node.name = id;
        node.position = positions.at(i);
        if (!quaternions.isEmpty()) node.quaternion = quaternions.at(i);
        node.floor = floor;
        next.nodes.push_back(node);
        ids.push_back(id);
    }
    applyDocument(next, positions.size() == 1
        ? QStringLiteral("添加 JSON 节点 %1").arg(ids.front())
        : QStringLiteral("批量添加 %1 个 JSON 节点").arg(ids.size()));
    if (createdIds) *createdIds = ids;
    return true;
}

bool JsonMapService::createEdge(const QString& from, const QString& to,
                                const QString& direction, bool curve,
                                int* createdIndex, const QStringList& types) {
    if (createdIndex) *createdIndex = -1;
    if (!writable() || from == to || !document_.node(from) || !document_.node(to) ||
        (direction != QStringLiteral("ONE") && direction != QStringLiteral("BOTH"))) {
        return false;
    }
    JsonMapDocument next = document_;

    const EdgeCreationMatch match = matchEdgeCreation(next, from, to, direction);
    if (match.covered) return false;
    if (match.reusableIndex >= 0) {
        JsonEdge& existing = next.edges[match.reusableIndex];
        existing.direction = QStringLiteral("BOTH");
        if (existing.types.isEmpty() && !types.isEmpty()) existing.types = types;
        applyDocument(next, QStringLiteral("补全 JSON 双向路径"));
        if (createdIndex) *createdIndex = match.reusableIndex;
        return true;
    }

    JsonEdge edge;
    edge.id = nextEdgeId();
    edge.from = from;
    edge.to = to;
    edge.direction = direction;
    edge.types = types.isEmpty() ? QStringList{QStringLiteral("standard")} : types;
    edge.rotationAllowed = true;
    if (curve) {
        const JsonNode* first = next.node(from);
        const JsonNode* second = next.node(to);
        JsonCurve value;
        value.controlPoints.push_back({first->position.x + (second->position.x - first->position.x) / 3.0,
                                       first->position.y + (second->position.y - first->position.y) / 3.0,
                                       first->position.z + (second->position.z - first->position.z) / 3.0});
        value.controlPoints.push_back({first->position.x + 2.0 * (second->position.x - first->position.x) / 3.0,
                                       first->position.y + 2.0 * (second->position.y - first->position.y) / 3.0,
                                       first->position.z + 2.0 * (second->position.z - first->position.z) / 3.0});
        edge.curve = value;
    }
    const int index = next.edges.size();
    next.edges.push_back(edge);
    applyDocument(next, curve ? QStringLiteral("创建 JSON 贝塞尔曲线")
                              : QStringLiteral("创建 JSON 路径"));
    if (createdIndex) *createdIndex = index;
    return true;
}

bool JsonMapService::canAppendEdge(const JsonMapDocument& document, const QString& from,
                                   const QString& to, const QString& direction) {
    const EdgeCreationMatch match = matchEdgeCreation(document, from, to, direction);
    return !match.covered && match.reusableIndex < 0;
}

QVector<int> JsonMapService::curvesToCompleteBidirectionally(const QStringList& nodeIds) const {
    QVector<int> indices;
    for (int i = 0; i + 1 < nodeIds.size(); ++i) {
        const QString& from = nodeIds.at(i);
        const QString& to = nodeIds.at(i + 1);
        if (from == to) continue;
        const EdgeCreationMatch match = matchEdgeCreation(document_, from, to, QStringLiteral("BOTH"));
        if (match.covered || match.reusableIndex < 0) continue;
        const JsonEdge& edge = document_.edges.at(match.reusableIndex);
        if (edge.direction == QStringLiteral("ONE") && edge.curve && !indices.contains(match.reusableIndex))
            indices.push_back(match.reusableIndex);
    }
    return indices;
}

bool JsonMapService::createEdgeSequence(const QStringList& nodeIds, const QString& direction,
                                        int* createdCount) {
    if (createdCount) *createdCount = 0;
    if (!writable() || nodeIds.size() < 2 ||
        (direction != QStringLiteral("ONE") && direction != QStringLiteral("BOTH"))) return false;
    for (const QString& id : nodeIds) {
        if (!document_.node(id)) return false;
    }

    JsonMapDocument next = document_;
    int changedCount = 0;
    bool hasSegment = false;
    for (int i = 0; i + 1 < nodeIds.size(); ++i) {
        if (nodeIds.at(i) == nodeIds.at(i + 1)) continue;
        hasSegment = true;
        const EdgeCreationMatch match = matchEdgeCreation(
            next, nodeIds.at(i), nodeIds.at(i + 1), direction);
        if (match.covered) continue;
        if (match.reusableIndex >= 0) {
            // Preserve endpoint order and curve geometry when completing the reverse direction.
            next.edges[match.reusableIndex].direction = QStringLiteral("BOTH");
            ++changedCount;
            continue;
        }
        JsonEdge edge;
        edge.id = nextAvailableEdgeId(next);
        edge.from = nodeIds.at(i);
        edge.to = nodeIds.at(i + 1);
        edge.direction = direction;
        edge.rotationAllowed = true;
        next.edges.push_back(edge);
        ++changedCount;
    }
    if (changedCount > 0)
        applyDocument(next, QStringLiteral("提交 %1 条 JSON 虚拟路径").arg(changedCount));
    if (createdCount) *createdCount = changedCount;
    return hasSegment;
}

bool JsonMapService::updateEdges(const QVector<int>& edgeIndices, const QStringList& types,
                                 double maxSpeed) {
    if (!writable() || edgeIndices.isEmpty() || types.isEmpty() ||
        !std::isfinite(maxSpeed) || maxSpeed < 0.0) return false;

    QStringList normalizedTypes;
    for (const QString& type : types) {
        const QString normalized = type.trimmed();
        if (!normalized.isEmpty() && !normalizedTypes.contains(normalized))
            normalizedTypes.push_back(normalized);
    }
    if (normalizedTypes.isEmpty()) return false;

    QSet<int> targets;
    for (int index : edgeIndices) {
        if (index >= 0 && index < document_.edges.size()) targets.insert(index);
    }
    if (targets.isEmpty()) return false;

    JsonMapDocument next = document_;
    int changed = 0;
    for (int index : targets) {
        JsonEdge& edge = next.edges[index];
        if (edge.types == normalizedTypes && edge.maxSpeed == maxSpeed) continue;
        edge.types = normalizedTypes;
        edge.maxSpeed = maxSpeed;
        ++changed;
    }
    if (changed == 0) return false;
    applyDocument(next, QStringLiteral("批量修改 %1 条 JSON 路径属性").arg(changed));
    return true;
}

bool JsonEdgePatch::isEmpty() const {
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        if (it.value().operation != JsonEdgePatchOperation::Keep) return false;
    }
    return true;
}

bool JsonMapService::patchEdges(const QVector<int>& edgeIndices, const JsonEdgePatch& patch,
                                const QString& commandText,
                                QString* errorMessage,
                                JsonEdgePatchResult* patchResult) {
    if (!writable() || edgeIndices.isEmpty() || patch.isEmpty()) return false;

    QVector<JsonEdgeId> targetIds;
    QSet<int> seen;
    for (int index : edgeIndices) {
        if (index < 0 || index >= document_.edges.size() || seen.contains(index)) continue;
        seen.insert(index);
        targetIds.push_back(document_.edges.at(index).id);
    }
    if (targetIds.isEmpty()) return false;

    JsonMapDocument next = document_;
    const QVector<JsonEdgeConflict> baseline = collectEdgeConflicts(document_);
    JsonEdgePatchResult committedResult;
    for (const JsonEdgeId& id : targetIds) {
        const int index = edgeIndexForId(next, id);
        if (index < 0) {
            if (errorMessage) *errorMessage = QStringLiteral("批量修改过程中路径已被拓扑操作移除。");
            return false;
        }
        const JsonEdge before = next.edges.at(index);
        QJsonObject target = JsonMapCodec::encodeEdge(before);
        if (!applyEdgePatch(&target, patch, errorMessage)) return false;
        const bool changed = JsonMapCodec::encodeEdge(before) != target;
        const EdgeEditResult result = replaceEdgeInDocument(
            &next, index, target, EdgeMergeAttributeSource::RequireSelection);
        if (result.status != EdgeEditStatus::Applied) {
            if (errorMessage) *errorMessage = result.message;
            return false;
        }
        if (changed) {
            committedResult.updatedEdgeIds.push_back(result.primaryId);
            ++committedResult.updatedCount;
        }
        if (before.direction == QStringLiteral("BOTH") &&
            target.value(QStringLiteral("direction")).toString() == QStringLiteral("ONE")) {
            if (!result.secondaryId) {
                if (errorMessage) *errorMessage = QStringLiteral("双向路径拆分未生成反向路径。");
                return false;
            }
            committedResult.createdEdgeIds.push_back(*result.secondaryId);
            ++committedResult.splitCount;
        }
    }

    // Only conflicts introduced by this edit block the commit; pre-existing
    // duplicates stay reported through diagnostics and the cleanup dialog.
    const QString topologyError = newEdgeTopologyError(baseline, next);
    if (!topologyError.isEmpty()) {
        if (errorMessage) *errorMessage = topologyError;
        return false;
    }
    QString validationError;
    if (introducesNewErrors(*workspace_, JsonMapCodec::encode(next), &validationError,
                            true)) {
        if (errorMessage) *errorMessage = validationError;
        return false;
    }
    if (JsonMapCodec::encode(next) == JsonMapCodec::encode(document_)) return false;
    applyDocument(next, commandText);
    if (patchResult) *patchResult = committedResult;
    return true;
}

bool JsonMapService::deleteEdges(const QVector<int>& edgeIndices) {
    if (!writable() || edgeIndices.isEmpty()) return false;
    QSet<int> removed;
    for (int index : edgeIndices) {
        if (index >= 0 && index < document_.edges.size()) removed.insert(index);
    }
    if (removed.isEmpty()) return false;
    JsonMapDocument next = document_;
    QVector<JsonEdge> retained;
    retained.reserve(next.edges.size() - removed.size());
    for (int index = 0; index < next.edges.size(); ++index) {
        if (!removed.contains(index)) retained.push_back(next.edges.at(index));
    }
    next.edges = retained;
    applyDocument(next, QStringLiteral("删除 %1 条路径").arg(removed.size()));
    return true;
}

QVector<JsonEdgeConflict> JsonMapService::edgeConflicts() const {
    return collectEdgeConflicts(document_);
}

QString JsonMapService::edgeConflictSummary() const {
    return edgeTopologyError(document_);
}

QString JsonMapService::edgeConflictStationSummary(int maxGroups) const {
    const QVector<JsonEdgeConflict> conflicts = collectEdgeConflicts(document_);
    if (conflicts.isEmpty()) return QString();

    auto stationText = [this](const QString& id) {
        const JsonNode* node = document_.node(id);
        if (!node || node->name.isEmpty()) return id;
        return QStringLiteral("%1(%2)").arg(id, node->name);
    };

    const int limit = maxGroups > 0 ? maxGroups : conflicts.size();
    QStringList listed;
    for (int i = 0; i < conflicts.size() && listed.size() < limit; ++i) {
        const JsonEdgeConflict& conflict = conflicts.at(i);
        QStringList ids;
        QStringList directions;
        QStringList endpoints;
        for (int index : conflict.edgeIndices) {
            if (index < 0 || index >= document_.edges.size()) continue;
            const JsonEdge& edge = document_.edges.at(index);
            ids.push_back(edgeIdText(edge.id));
            directions.push_back(edge.direction);
            const QString pair = edge.direction == QStringLiteral("BOTH")
                ? QStringLiteral("%1 ↔ %2").arg(stationText(edge.from), stationText(edge.to))
                : QStringLiteral("%1 → %2").arg(stationText(edge.from), stationText(edge.to));
            if (!endpoints.contains(pair)) endpoints.push_back(pair);
        }
        QString directionText;
        if (!directions.isEmpty() &&
            std::all_of(directions.cbegin(), directions.cend(),
                        [&directions](const QString& value) {
                            return value == directions.first();
                        })) {
            directionText = directions.first();
        } else {
            directionText = directions.join(QStringLiteral("、"));
        }
        listed.push_back(QStringLiteral("[%1] %2：ID %3（%4）")
                             .arg(i + 1)
                             .arg(endpoints.join(QStringLiteral(" / ")),
                                  ids.join(QStringLiteral("、")),
                                  directionText));
    }
    if (conflicts.size() > listed.size())
        listed.push_back(QStringLiteral("另有 %1 处未列出").arg(conflicts.size() - listed.size()));
    return listed.join(QStringLiteral("；"));
}

bool JsonMapService::deleteNodes(const QStringList& nodeIds) {
    if (!writable() || nodeIds.isEmpty()) return false;
    QSet<QString> removed;
    for (const QString& id : nodeIds) removed.insert(id);
    JsonMapDocument next = document_;
    next.nodes.erase(std::remove_if(next.nodes.begin(), next.nodes.end(),
                                    [&removed](const JsonNode& node) { return removed.contains(node.id); }),
                     next.nodes.end());
    next.edges.erase(std::remove_if(next.edges.begin(), next.edges.end(),
                                    [&removed](const JsonEdge& edge) {
                                        return removed.contains(edge.from) || removed.contains(edge.to);
                                    }), next.edges.end());
    next.bindings.erase(std::remove_if(next.bindings.begin(), next.bindings.end(),
                                       [&removed](const JsonBinding& binding) {
                                           return removed.contains(binding.pointId);
                                       }), next.bindings.end());
    next.landmarks.erase(std::remove_if(next.landmarks.begin(), next.landmarks.end(),
                                        [&removed](const JsonLandmark& landmark) {
                                            return removed.contains(landmark.nodeId);
                                        }), next.landmarks.end());
    QSet<QString> affectedZoneIds;
    for (JsonZone& zone : next.zones) {
        for (JsonZoneMember& member : zone.members) {
            for (const QString& id : removed) {
                if (member.nodes.removeAll(id) > 0) affectedZoneIds.insert(zone.id);
            }
        }
    }
    removeEmptyZones(next, affectedZoneIds);
    applyDocument(next, QStringLiteral("删除 %1 个 JSON 节点及引用").arg(removed.size()));
    return true;
}

bool JsonMapService::deleteZone(const QString& zoneId) {
    if (!writable() || zoneId.isEmpty()) return false;
    JsonMapDocument next = document_;
    if (!removeZones(next, QSet<QString>{zoneId})) return false;
    applyDocument(next, QStringLiteral("删除 JSON 区域 %1").arg(zoneId));
    return true;
}

bool JsonMapService::setNodesFloor(const QStringList& nodeIds, int floor) {
    if (!writable() || nodeIds.isEmpty()) return false;
    QSet<QString> selected;
    for (const QString& id : nodeIds) selected.insert(id);
    JsonMapDocument next = document_;
    int changed = 0;
    for (JsonNode& node : next.nodes) {
        if (selected.contains(node.id) && node.floor != floor) {
            node.floor = floor;
            ++changed;
        }
    }
    if (changed == 0) return false;
    applyDocument(next, QStringLiteral("修改 %1 个站点楼层为 %2").arg(changed).arg(floor));
    return true;
}

bool JsonMapService::addBinding(const QString& nodeId, const QString& type,
                                int* createdIndex, QString* errorMessage) {
    if (!writable()) return false;
    const JsonNode* target = node(nodeId);
    static const QSet<QString> supported{
        QStringLiteral("ACTION"), QStringLiteral("PRE_POINT"),
        QStringLiteral("CHARGE"), QStringLiteral("STOP"),
        QStringLiteral("DETECT"), QStringLiteral("CONNECT"),
        QStringLiteral("WAIT"), QStringLiteral("STOCK")};
    if (!target || !supported.contains(type)) {
        if (errorMessage) *errorMessage = QStringLiteral("站点不存在或 Binding 类型不受支持。");
        return false;
    }
    QJsonObject object{{QStringLiteral("pointId"), nodeId},
                       {QStringLiteral("pointName"), target->name},
                       {QStringLiteral("type"), type}};
    if (type == QStringLiteral("ACTION") || type == QStringLiteral("PRE_POINT")) {
        object[QStringLiteral("actionRules")] = QJsonArray{
            QJsonObject{{QStringLiteral("actions"), QJsonArray{
                QJsonObject{{QStringLiteral("type"), QStringLiteral("lift")},
                            {QStringLiteral("params"), 0.0}}}}}};
    }
    if (type == QStringLiteral("PRE_POINT"))
        object[QStringLiteral("boundCarports")] = QJsonArray();
    if (type == QStringLiteral("CHARGE")) {
        object[QStringLiteral("chargerIp")] = QString();
        object[QStringLiteral("boundVehicleIps")] = QJsonArray();
        object[QStringLiteral("boundVehicleNames")] = QJsonArray();
    }
    if (type == QStringLiteral("STOP")) {
        object[QStringLiteral("boundVehicleIps")] = QJsonArray();
        object[QStringLiteral("boundVehicleNames")] = QJsonArray();
    }
    if (type == QStringLiteral("DETECT")) {
        object[QStringLiteral("modules")] = QJsonArray();
        object[QStringLiteral("enabled")] = true;
        object[QStringLiteral("actionType")] = 0;
        object[QStringLiteral("actionMode")] = 0;
    }
    if (type == QStringLiteral("CONNECT")) {
        object[QStringLiteral("modules")] = QJsonArray{
            QJsonObject{{QStringLiteral("code"), QStringLiteral("module_1")},
                        {QStringLiteral("type"), QStringLiteral("custom")}}};
    }
    if (type == QStringLiteral("WAIT")) object[QStringLiteral("walkRequest")] = 0;
    if (type == QStringLiteral("STOCK")) {
        object[QStringLiteral("geometry")] = defaultStockGeometry();
        object[QStringLiteral("stockProperties")] = QJsonObject();
        object[QStringLiteral("linkedActions")] = QJsonArray();
    }
    return addBinding(object, createdIndex, errorMessage);
}

bool JsonMapService::addBinding(const QJsonObject& object, int* createdIndex,
                                QString* errorMessage) {
    if (!writable()) return false;
    JsonBinding binding;
    if (!JsonMapCodec::decodeBinding(object, &binding)) {
        if (errorMessage) *errorMessage = QStringLiteral("无法创建当前 Binding 类型。");
        return false;
    }
    const JsonNode* target = node(binding.pointId);
    if (!target) {
        if (errorMessage) *errorMessage = QStringLiteral("Binding 引用的站点不存在。");
        return false;
    }
    binding.pointName = target->name;
    binding.rowId = QUuid::createUuid();
    JsonMapDocument next = document_;
    const int index = next.bindings.size();
    next.bindings.push_back(binding);
    const JsonBundle candidate = JsonMapCodec::encode(next);
    if (introducesNewErrors(*workspace_, candidate, errorMessage)) return false;
    applyDocument(next, QStringLiteral("站点 %1 添加 %2 属性")
                            .arg(binding.pointId, binding.type));
    if (createdIndex) *createdIndex = index;
    return true;
}

bool JsonMapService::upsertBindings(const QVector<QJsonObject>& objects,
                                    const QString& commandText,
                                    QString* errorMessage) {
    if (!writable()) return false;
    if (objects.isEmpty()) return false;

    JsonMapDocument next = document_;
    for (const QJsonObject& object : objects) {
        JsonBinding value;
        if (!JsonMapCodec::decodeBinding(object, &value)) {
            if (errorMessage) *errorMessage = QStringLiteral("无法创建当前 Binding 类型。");
            return false;
        }
        const JsonNode* target = next.node(value.pointId);
        if (!target) {
            if (errorMessage) *errorMessage = QStringLiteral("Binding 引用的站点不存在。");
            return false;
        }
        value.pointName = target->name;

        // 同一站点同一类型只保留一份：已存在则覆盖，否则追加
        int existing = -1;
        for (int i = 0; i < next.bindings.size(); ++i) {
            if (next.bindings.at(i).pointId == value.pointId &&
                next.bindings.at(i).type == value.type) {
                existing = i;
                break;
            }
        }
        if (existing >= 0) {
            value.rowId = next.bindings.at(existing).rowId;
            next.bindings[existing] = value;
        } else {
            value.rowId = QUuid::createUuid();
            next.bindings.push_back(value);
        }
    }

    const JsonBundle candidate = JsonMapCodec::encode(next);
    if (introducesNewErrors(*workspace_, candidate, errorMessage)) return false;
    // 内容没有变化时视为成功，避免“未做修改”被当成保存失败
    if (candidate == JsonMapCodec::encode(document_)) return true;
    applyDocument(next, commandText.isEmpty()
                              ? QStringLiteral("批量设置 %1 个站点的属性").arg(objects.size())
                              : commandText);
    return true;
}

bool JsonMapService::deployConnect(const QString& nodeId, const QString& moduleType,
                                   const QString& code, const QString& pairNodeId,
                                   QString* errorMessage) {
    auto fail = [errorMessage](const QString& message) {
        if (errorMessage) *errorMessage = message;
        return false;
    };
    if (!writable()) return fail(QStringLiteral("当前地图不可编辑。"));
    if (!document_.node(nodeId)) return fail(QStringLiteral("当前站点不存在。"));
    const QString trimmedCode = code.trimmed();
    if (trimmedCode.isEmpty()) return fail(QStringLiteral("设备编码不能为空。"));

    JsonMapDocument next = document_;
    if (moduleType == QStringLiteral("door")) {
        if (pairNodeId.isEmpty() || pairNodeId == nodeId || !document_.node(pairNodeId))
            return fail(QStringLiteral("请选择一个有效的门控配对站点。"));
        if (!hasDirectedEdge(document_, nodeId, pairNodeId) ||
            !hasDirectedEdge(document_, pairNodeId, nodeId)) {
            return fail(QStringLiteral("门控配对站点之间必须同时存在双向有向路径。"));
        }
        replaceConnectModule(connectBinding(&next, nodeId), trimmedCode, moduleType,
                             {connectAction(QStringLiteral("open"), QString(), pairNodeId),
                              connectAction(QStringLiteral("close"), pairNodeId)});
        replaceConnectModule(connectBinding(&next, pairNodeId), trimmedCode, moduleType,
                             {connectAction(QStringLiteral("open"), QString(), nodeId),
                              connectAction(QStringLiteral("close"), nodeId)});
    } else if (moduleType == QStringLiteral("elevator")) {
        const QStringList currentIncoming = incomingNodes(document_, nodeId);
        const QStringList currentOutgoing = outgoingNodes(document_, nodeId);
        QString transferId;
        QString hallId;
        if (currentIncoming.size() == 1 && currentOutgoing.size() == 1 &&
            currentIncoming.front() == currentOutgoing.front() &&
            hasDirectedEdge(document_, currentIncoming.front(), nodeId) &&
            hasDirectedEdge(document_, nodeId, currentIncoming.front())) {
            transferId = nodeId;
            hallId = currentIncoming.front();
        } else {
            QSet<QString> candidates;
            for (const QString& candidate : currentIncoming) {
                const QStringList incoming = incomingNodes(document_, candidate);
                const QStringList outgoing = outgoingNodes(document_, candidate);
                if (incoming.size() == 1 && outgoing.size() == 1 &&
                    incoming.front() == nodeId && outgoing.front() == nodeId &&
                    hasDirectedEdge(document_, nodeId, candidate) &&
                    hasDirectedEdge(document_, candidate, nodeId)) candidates.insert(candidate);
            }
            for (const QString& candidate : currentOutgoing) {
                const QStringList incoming = incomingNodes(document_, candidate);
                const QStringList outgoing = outgoingNodes(document_, candidate);
                if (incoming.size() == 1 && outgoing.size() == 1 &&
                    incoming.front() == nodeId && outgoing.front() == nodeId &&
                    hasDirectedEdge(document_, nodeId, candidate) &&
                    hasDirectedEdge(document_, candidate, nodeId)) candidates.insert(candidate);
            }
            if (candidates.size() != 1)
                return fail(QStringLiteral("无法唯一识别与当前呼梯点配对的转运点。"));
            hallId = nodeId;
            transferId = *candidates.cbegin();
        }

        const QStringList hallIncoming = incomingNodes(document_, hallId);
        const QStringList hallOutgoing = outgoingNodes(document_, hallId);
        QStringList externalIncoming;
        QStringList externalOutgoing;
        for (const QString& id : hallIncoming) if (id != transferId) externalIncoming.push_back(id);
        for (const QString& id : hallOutgoing) if (id != transferId) externalOutgoing.push_back(id);
        if (externalIncoming.isEmpty() || externalOutgoing.isEmpty()) {
            return fail(QStringLiteral("呼梯点必须至少有一个电梯外入站前驱和一个电梯外出站后驱。"));
        }
        QVector<JsonConnectAction> hallActions;
        hallActions.push_back(elevatorConnectAction(
            QStringLiteral("call"), QString(), transferId));
        // release 在路线从配对轿厢点进入呼梯点时触发；普通后继只用于
        // 拓扑校验，不能编码为 release.toNodeId。
        hallActions.push_back(elevatorConnectAction(
            QStringLiteral("release"), transferId));
        replaceConnectModule(connectBinding(&next, hallId), trimmedCode, moduleType, hallActions,
                             QStringLiteral("elevator_hall"));
        replaceConnectModule(connectBinding(&next, transferId), trimmedCode, moduleType,
                             {elevatorConnectAction(QStringLiteral("transfer"), hallId),
                              elevatorConnectAction(
                                  QStringLiteral("call"), QString(), hallId)},
                             QStringLiteral("elevator_cabin"));
    } else {
        return fail(QStringLiteral("一键部署仅支持门控或梯控。"));
    }

    QString validationError;
    if (introducesNewErrors(*workspace_, JsonMapCodec::encode(next), &validationError))
        return fail(validationError);
    applyDocument(next, QStringLiteral("一键部署 %1 对接点").arg(moduleType == QStringLiteral("door")
        ? QStringLiteral("门控") : QStringLiteral("梯控")));
    return true;
}

bool JsonMapService::deleteBindings(const QVector<int>& bindingIndices) {
    if (!writable() || bindingIndices.isEmpty()) return false;
    QSet<int> removed;
    for (int index : bindingIndices) {
        if (index >= 0 && index < document_.bindings.size()) removed.insert(index);
    }
    if (removed.isEmpty()) return false;
    JsonMapDocument next = document_;
    QVector<JsonBinding> retained;
    retained.reserve(next.bindings.size() - removed.size());
    for (int index = 0; index < next.bindings.size(); ++index) {
        if (!removed.contains(index)) retained.push_back(next.bindings.at(index));
    }
    next.bindings = retained;
    applyDocument(next, QStringLiteral("删除 %1 个站点属性").arg(removed.size()));
    return true;
}

bool JsonMapService::addNodesToZone(const QStringList& nodeIds, const QString& zoneId) {
    if (!writable() || nodeIds.isEmpty() || zoneId.isEmpty()) return false;
    QSet<QString> validNodes;
    for (const QString& id : nodeIds) {
        if (node(id)) validNodes.insert(id);
    }
    if (validNodes.isEmpty()) return false;
    JsonMapDocument next = document_;
    for (JsonZone& zone : next.zones) {
        if (zone.id != zoneId) continue;
        JsonZoneMember* target = nullptr;
        for (JsonZoneMember& member : zone.members) {
            if (member.type == QStringLiteral("node_group")) {
                target = &member;
                break;
            }
        }
        if (!target) {
            JsonZoneMember member;
            member.type = QStringLiteral("node_group");
            member.name = QStringLiteral("关联站点");
            member.id = QStringLiteral("context_nodes");
            zone.members.push_back(member);
            target = &zone.members.back();
        }
        int changed = 0;
        for (const QString& id : validNodes) {
            bool alreadyPresent = false;
            for (const JsonZoneMember& member : zone.members) {
                if (member.type == QStringLiteral("node_group") && member.nodes.contains(id)) {
                    alreadyPresent = true;
                    break;
                }
            }
            if (!alreadyPresent) {
                target->nodes.push_back(id);
                ++changed;
            }
        }
        if (changed == 0) return false;
        applyDocument(next, QStringLiteral("%1 区域添加 %2 个站点").arg(zone.name).arg(changed));
        return true;
    }
    return false;
}

bool JsonMapService::removeNodesFromZone(const QStringList& nodeIds, const QString& zoneId) {
    if (!writable() || nodeIds.isEmpty() || zoneId.isEmpty()) return false;
    QSet<QString> removed;
    for (const QString& id : nodeIds) removed.insert(id);
    JsonMapDocument next = document_;
    for (JsonZone& zone : next.zones) {
        if (zone.id != zoneId) continue;
        int changed = 0;
        for (JsonZoneMember& member : zone.members) {
            if (member.type != QStringLiteral("node_group")) continue;
            for (const QString& id : removed) changed += member.nodes.removeAll(id);
        }
        if (changed == 0) return false;
        const QString commandText = QStringLiteral("%1 区域移除 %2 个站点")
                                        .arg(zone.name).arg(changed);
        removeEmptyZones(next, QSet<QString>{zoneId});
        applyDocument(next, commandText);
        return true;
    }
    return false;
}

bool JsonMapService::createZoneWithNodes(const QString& name, const QString& type,
                                         const QStringList& nodeIds, QString* createdId) {
    return createZoneWithNodes(name, type, {}, nodeIds, createdId);
}

bool JsonMapService::createZoneWithNodes(const QString& name, const QString& type,
                                         const QStringList& subTypes,
                                         const QStringList& nodeIds,
                                         QString* createdId) {
    return createZoneWithNodes(name, type, subTypes, nodeIds,
                               QStringLiteral("node_group"), createdId);
}

bool JsonMapService::createZoneWithNodes(const QString& name, const QString& type,
                                         const QStringList& subTypes,
                                         const QStringList& nodeIds,
                                         const QString& memberType,
                                         QString* createdId) {
    if (!writable() || name.trimmed().isEmpty() || nodeIds.isEmpty()) return false;
    if (memberType != QStringLiteral("node_group") &&
        memberType != QStringLiteral("polygon")) return false;
    static const QSet<QString> supportedTypes{
        QStringLiteral("STORAGE"), QStringLiteral("PARKING"),
        QStringLiteral("CHARGING"), QStringLiteral("RESTRICTED"),
        QStringLiteral("SPEED_LIMIT"), QStringLiteral("NARROW"),
        QStringLiteral("ENTRY"), QStringLiteral("EXIT"),
        QStringLiteral("WORKSPACE"), QStringLiteral("GENERIC"),
        QStringLiteral("KEYPOINT")};
    static const QSet<QString> supportedSubTypes{
        QStringLiteral("ROUTE"), QStringLiteral("RESTRICTED"),
        QStringLiteral("PUBLIC_RESTRICTED"), QStringLiteral("WORKSPACE"),
        QStringLiteral("DANGER"), QStringLiteral("ZONE_RESTRICTED"),
        QStringLiteral("ASSOCIATED"), QStringLiteral("STAGING"),
        QStringLiteral("DEADLOCK_AVOID")};
    if (!supportedTypes.contains(type)) return false;
    const QString trimmedName = name.trimmed();
    for (const JsonZone& zone : document_.zones) {
        if (zone.name.trimmed() == trimmedName) return false;
    }
    QSet<QString> uniqueSubTypes;
    for (const QString& subType : subTypes) {
        if (!supportedSubTypes.contains(subType) || uniqueSubTypes.contains(subType)) return false;
        uniqueSubTypes.insert(subType);
    }
    QSet<QString> validNodes;
    for (const QString& id : nodeIds) {
        if (node(id)) validNodes.insert(id);
    }
    if (validNodes.isEmpty()) return false;
    if (memberType == QStringLiteral("polygon") && validNodes.size() < 3) return false;
    QSet<QString> used;
    for (const JsonZone& zone : document_.zones) used.insert(zone.id);
    int number = 1;
    QString id;
    do { id = QStringLiteral("ZONE_%1").arg(number++, 3, 10, QLatin1Char('0')); }
    while (used.contains(id));
    JsonZone zone;
    zone.id = id;
    zone.name = trimmedName;
    zone.type = type;
    zone.subTypes = subTypes;
    JsonZoneMember member;
    member.type = memberType;
    member.name = QStringLiteral("关联站点");
    member.id = QStringLiteral("001");
    member.nodes = validNodes.values();
    if (memberType == QStringLiteral("polygon")) {
        double centerX = 0.0;
        double centerY = 0.0;
        for (const QString& id : member.nodes) {
            const JsonNode* selectedNode = node(id);
            centerX += selectedNode->position.x;
            centerY += selectedNode->position.y;
        }
        centerX /= member.nodes.size();
        centerY /= member.nodes.size();
        std::sort(member.nodes.begin(), member.nodes.end(),
                  [this, centerX, centerY](const QString& lhs, const QString& rhs) {
            const JsonNode* left = node(lhs);
            const JsonNode* right = node(rhs);
            const double leftAngle = std::atan2(left->position.y - centerY,
                                                left->position.x - centerX);
            const double rightAngle = std::atan2(right->position.y - centerY,
                                                 right->position.x - centerX);
            if (leftAngle != rightAngle) return leftAngle < rightAngle;
            const double leftDistance = std::hypot(left->position.x - centerX,
                                                   left->position.y - centerY);
            const double rightDistance = std::hypot(right->position.x - centerX,
                                                    right->position.y - centerY);
            if (leftDistance != rightDistance) return leftDistance < rightDistance;
            return lhs < rhs;
        });
    }
    zone.members.push_back(member);
    JsonMapDocument next = document_;
    next.zones.push_back(zone);
    QString validationError;
    if (introducesNewErrors(*workspace_, JsonMapCodec::encode(next), &validationError))
        return false;
    applyDocument(next, QStringLiteral("创建 %1 区域并添加 %2 个站点")
                            .arg(zone.name).arg(member.nodes.size()));
    if (createdId) *createdId = id;
    return true;
}

bool JsonMapService::moveNodes(const QStringList& nodeIds, double dx, double dy, double dz) {
    return moveNodesImpl(nodeIds, dx, dy, dz, false);
}

bool JsonMapService::previewMoveNodes(const QStringList& nodeIds,
                                      double dx, double dy, double dz) {
    return moveNodesImpl(nodeIds, dx, dy, dz, true);
}

bool JsonMapService::moveNodesImpl(const QStringList& nodeIds, double dx, double dy,
                                   double dz, bool preview) {
    if (!writable() || nodeIds.isEmpty()) return false;
    QSet<QString> selected;
    for (const QString& id : nodeIds) selected.insert(id);
    JsonMapDocument next;
    JsonMapDocument* target = &document_;
    if (!preview) {
        next = document_;
        target = &next;
    }
    bool changed = false;
    for (JsonNode& node : target->nodes) {
        if (!selected.contains(node.id)) continue;
        node.position.x += dx;
        node.position.y += dy;
        node.position.z += dz;
        changed = true;
    }
    if (!changed) return false;
    for (JsonEdge& edge : target->edges) {
        if (!edge.curve || !selected.contains(edge.from) || !selected.contains(edge.to)) continue;
        for (JsonPoint& point : edge.curve->controlPoints) {
            point.x += dx;
            point.y += dy;
            point.z += dz;
        }
    }
    QStringList mergeIds = nodeIds;
    mergeIds.sort();
    if (preview) {
        emit previewNodesChanged(mergeIds);
    } else {
        workspace_->replaceNodeTransforms(
            next, mergeIds, QStringLiteral("移动 JSON 节点"),
            QStringLiteral("move:") + mergeIds.join(QLatin1Char(',')));
    }
    return true;
}

bool JsonMapService::rotateNodes(const QStringList& nodeIds, double yawRadians) {
    return rotateNodesImpl(nodeIds, yawRadians, false);
}

bool JsonMapService::previewRotateNodes(const QStringList& nodeIds, double yawRadians) {
    return rotateNodesImpl(nodeIds, yawRadians, true);
}

bool JsonMapService::rotateNodesImpl(const QStringList& nodeIds, double yawRadians,
                                     bool preview) {
    if (!writable() || nodeIds.isEmpty()) return false;
    QSet<QString> selected;
    for (const QString& id : nodeIds) selected.insert(id);
    JsonMapDocument next;
    JsonMapDocument* target = &document_;
    if (!preview) {
        next = document_;
        target = &next;
    }
    const double half = yawRadians / 2.0;
    const double dz = std::sin(half);
    const double dw = std::cos(half);
    bool changed = false;
    for (JsonNode& node : target->nodes) {
        if (!selected.contains(node.id)) continue;
        const JsonQuaternion old = node.quaternion;
        node.quaternion.x = dw * old.x - dz * old.y;
        node.quaternion.y = dw * old.y + dz * old.x;
        node.quaternion.z = dw * old.z + dz * old.w;
        node.quaternion.w = dw * old.w - dz * old.z;
        changed = true;
    }
    if (!changed) return false;
    QStringList mergeIds = nodeIds;
    mergeIds.sort();
    if (preview) {
        emit previewNodesChanged(mergeIds);
    } else {
        workspace_->replaceNodeTransforms(
            next, mergeIds, QStringLiteral("旋转 JSON 节点"),
            QStringLiteral("rotate:") + mergeIds.join(QLatin1Char(',')));
    }
    return true;
}

bool JsonMapService::rotateNodesAroundCenter(const QStringList& nodeIds, double centerX,
                                             double centerY, double yawRadians) {
    return rotateNodesAroundCenterImpl(nodeIds, centerX, centerY, yawRadians, false);
}

bool JsonMapService::previewRotateNodesAroundCenter(const QStringList& nodeIds, double centerX,
                                                    double centerY, double yawRadians) {
    return rotateNodesAroundCenterImpl(nodeIds, centerX, centerY, yawRadians, true);
}

bool JsonMapService::rotateNodesAroundCenterImpl(const QStringList& nodeIds, double centerX,
                                                 double centerY, double yawRadians,
                                                 bool preview) {
    if (!writable() || nodeIds.isEmpty()) return false;

    QSet<QString> selected;
    for (const QString& id : nodeIds) selected.insert(id);

    // 预览时直接改 document_；提交时改副本，由 replaceNodeTransforms 原子替换
    JsonMapDocument next;
    JsonMapDocument* target = &document_;
    if (!preview) {
        next = document_;
        target = &next;
    }

    bool changed = false;
    for (JsonNode& node : target->nodes) {
        if (!selected.contains(node.id)) continue;

        // 共用数学：XY 平面绕中心旋转 + yaw 叠加（两协议页共用，见 station_transform.h）
        rotatePointAroundXY(node.position.x, node.position.y, centerX, centerY, yawRadians);
        addYawToQuaternion(node.quaternion.x, node.quaternion.y,
                           node.quaternion.z, node.quaternion.w, yawRadians);
        changed = true;
    }

    // 曲线控制点联动：controlPoints 是世界坐标，站点转了控制点不转曲线就会变形。
    // 仅在 from 与 to 都在选区内时处理（另一端没动，改了反而不对）。
    // 注意：replaceNodeTransforms 提交时会自动把这类边纳入撤销记录，此处无需额外处理。
    for (JsonEdge& edge : target->edges) {
        if (!edge.curve) continue;
        if (!selected.contains(edge.from) || !selected.contains(edge.to)) continue;
        for (JsonPoint& cp : edge.curve->controlPoints) {
            // 控制点只做位置旋转，不改朝向
            rotatePointAroundXY(cp.x, cp.y, centerX, centerY, yawRadians);
        }
    }

    if (!changed) return false;

    QStringList mergeIds = nodeIds;
    mergeIds.sort();
    if (preview) {
        emit previewNodesChanged(mergeIds);
    } else {
        workspace_->replaceNodeTransforms(
            next, mergeIds, QStringLiteral("整体旋转 JSON 节点"),
            QStringLiteral("groupRotate:") + mergeIds.join(QLatin1Char(',')));
    }
    return true;
}

bool JsonMapService::renameNode(const QString& nodeId, const QString& name) {
    if (!writable()) return false;
    JsonMapDocument next = document_;
    JsonNode* node = next.node(nodeId);
    if (!node || node->name == name) return false;
    node->name = name;
    for (JsonBinding& binding : next.bindings) {
        if (binding.pointId == nodeId) binding.pointName = name;
    }
    applyDocument(next, QStringLiteral("修改 JSON 节点名称"));
    return true;
}

bool JsonMapService::setCurveControl(int edgeIndex, int controlIndex,
                                     const JsonPoint& point, bool preview) {
    if (!writable() || edgeIndex < 0 || edgeIndex >= document_.edges.size()) return false;
    JsonMapDocument next;
    JsonMapDocument* target = &document_;
    if (!preview) {
        next = document_;
        target = &next;
    }
    JsonEdge& edge = target->edges[edgeIndex];
    if (!edge.curve || controlIndex < 0 || controlIndex >= edge.curve->controlPoints.size()) return false;
    edge.curve->controlPoints[controlIndex] = point;
    if (preview) {
        emit previewEdgeChanged(edgeIndex);
    } else {
        workspace_->replaceEdge(edgeIndex, edge,
                                QStringLiteral("拖动 JSON 贝塞尔控制点"));
    }
    return true;
}

EdgeEditResult JsonMapService::replaceEdgeRecord(
    int edgeIndex, const QJsonObject& object, const QString& commandText,
    EdgeMergeAttributeSource mergeSource) {
    if (!writable() || edgeIndex < 0 || edgeIndex >= document_.edges.size()) {
        EdgeEditResult result;
        result.message = QStringLiteral("路径不存在或当前地图不可编辑。");
        return result;
    }

    JsonMapDocument next = document_;
    const QVector<JsonEdgeConflict> baseline = collectEdgeConflicts(document_);
    EdgeEditResult result = replaceEdgeInDocument(&next, edgeIndex, object, mergeSource);
    if (result.status != EdgeEditStatus::Applied) return result;

    const QString topologyError = newEdgeTopologyError(baseline, next);
    if (!topologyError.isEmpty()) {
        result.status = EdgeEditStatus::Rejected;
        result.message = topologyError;
        return result;
    }
    QString validationError;
    if (introducesNewErrors(*workspace_, JsonMapCodec::encode(next), &validationError,
                            true)) {
        result.status = EdgeEditStatus::Rejected;
        result.message = validationError;
        return result;
    }
    result.primaryId = next.edges.at(result.primaryIndex).id;
    if (result.secondaryIndex >= 0 && result.secondaryIndex < next.edges.size()) {
        result.secondaryId = next.edges.at(result.secondaryIndex).id;
    }
    applyDocument(next, commandText);
    return result;
}

bool JsonMapService::replaceRecord(const QString& fileName, int index,
                                   const QJsonObject& object, const QString& commandText,
                                   QString* errorMessage) {
    if (!writable()) return false;
    if (fileName == QStringLiteral("edges.json")) {
        const EdgeEditResult result = replaceEdgeRecord(index, object, commandText);
        if (result.status == EdgeEditStatus::Applied) return true;
        if (errorMessage) *errorMessage = result.message;
        return false;
    }
    JsonMapDocument next = document_;
    bool valid = false;
    if (fileName == QStringLiteral("nodes.json") && index >= 0 && index < next.nodes.size()) {
        JsonNode value;
        valid = JsonMapCodec::decodeNode(object, &value);
        if (valid && value.id != next.nodes.at(index).id) {
            if (errorMessage) *errorMessage = QStringLiteral("节点 ID 不可在属性编辑器中修改。");
            return false;
        }
        if (valid) {
            next.nodes[index] = value;
            for (JsonBinding& binding : next.bindings) {
                if (binding.pointId == value.id) binding.pointName = value.name;
            }
        }
    } else if (fileName == QStringLiteral("bindings.json") && index >= 0 && index < next.bindings.size()) {
        JsonBinding value;
        valid = JsonMapCodec::decodeBinding(object, &value);
        if (valid) {
            value.rowId = next.bindings.at(index).rowId;
            next.bindings[index] = value;
        }
    } else if (fileName == QStringLiteral("zones.json") && index >= 0 && index < next.zones.size()) {
        JsonZone value;
        valid = JsonMapCodec::decodeZone(object, &value);
        if (valid) next.zones[index] = value;
    } else if (fileName == QStringLiteral("landmarks.json") && index >= 0 && index < next.landmarks.size()) {
        JsonLandmark value;
        valid = JsonMapCodec::decodeLandmark(object, &value);
        if (valid) next.landmarks[index] = value;
    }
    if (!valid) {
        if (errorMessage) *errorMessage = QStringLiteral("记录缺少协议必填字段，或字段类型不符合 schema_v2。");
        return false;
    }
    const JsonBundle candidate = JsonMapCodec::encode(next);
    if (introducesNewErrors(*workspace_, candidate, errorMessage)) return false;
    applyDocument(next, commandText);
    return true;
}

bool JsonMapService::replaceBindings(const QVector<int>& indices,
                                     const QVector<QJsonObject>& objects,
                                     const QString& commandText, QString* errorMessage) {
    if (!writable() || indices.isEmpty() || indices.size() != objects.size()) return false;
    JsonMapDocument next = document_;
    QSet<int> seen;
    for (int i = 0; i < indices.size(); ++i) {
        const int index = indices.at(i);
        if (index < 0 || index >= next.bindings.size() || seen.contains(index)) {
            if (errorMessage) *errorMessage = QStringLiteral("绑定索引无效。");
            return false;
        }
        seen.insert(index);
        JsonBinding value;
        if (!JsonMapCodec::decodeBinding(objects.at(i), &value)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("记录缺少协议必填字段，或字段类型不符合 schema_v2。");
            return false;
        }
        const JsonBinding& original = next.bindings.at(index);
        if (value.pointId != original.pointId || value.type != original.type) {
            if (errorMessage)
                *errorMessage = QStringLiteral("绑定 %1 的节点或类型不可在此处修改。").arg(index);
            return false;
        }
        value.rowId = original.rowId;
        next.bindings[index] = value;
    }
    const JsonBundle candidate = JsonMapCodec::encode(next);
    if (introducesNewErrors(*workspace_, candidate, errorMessage)) return false;
    if (JsonMapCodec::encode(next) == JsonMapCodec::encode(document_)) return false;
    applyDocument(next, commandText);
    return true;
}

}  // namespace jsonv2
}  // namespace forklift_nav
