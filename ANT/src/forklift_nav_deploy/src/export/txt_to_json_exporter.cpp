#include "forklift_nav_deploy/export/txt_to_json_exporter.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"

namespace forklift_nav {

namespace {

QString nodeId(int id) {
    return QStringLiteral("N%1").arg(id, 3, 10, QLatin1Char('0'));
}

QString pathTypeName(EPathType type) {
    switch (type) {
        case EPathType::NO_AVOID: return QStringLiteral("standard");
        case EPathType::REVERSE: return QStringLiteral("reverse");
        case EPathType::RAMP: return QStringLiteral("slope_up");
        case EPathType::NORMAL:
        default: return QStringLiteral("standard");
    }
}

QString actionTypeName(EActionType type) {
    return type == EActionType::LOWER ? QStringLiteral("lower") : QStringLiteral("lift");
}

QString zoneTypeName(ERegionType type) {
    Q_UNUSED(type);
    return QStringLiteral("GENERIC");
}

QString zoneSubTypeName(ERegionType type) {
    switch (type) {
        case ERegionType::ZONE: return QStringLiteral("RESTRICTED");
        case ERegionType::COMMON: return QStringLiteral("PUBLIC_RESTRICTED");
        case ERegionType::NODE:
        default: return QStringLiteral("ROUTE");
    }
}

QString moduleTypeName(int type, bool elevatorTypeOne) {
    if (elevatorTypeOne && type == 1) return QStringLiteral("elevator");
    switch (type) {
        case 2: return QStringLiteral("camera");
        case 3: return QStringLiteral("conveyor");
        case 4: return QStringLiteral("door");
        case 5: return QStringLiteral("elevator");
        case 9: return QStringLiteral("custom");
        default: return QStringLiteral("sensor");
    }
}

bool isElevatorConnectStation(const Station& station) {
    if (!station.connect) return false;
    return std::any_of(station.connect->modules.cbegin(), station.connect->modules.cend(),
                       [](const ModuleBind& module) { return module.type == 1; });
}

QJsonArray actionArray(const std::vector<ActionItem>& actions) {
    QJsonArray result;
    for (const ActionItem& action : actions) {
        result.append(QJsonObject{{"type", actionTypeName(action.type)}, {"params", action.param}});
    }
    return result;
}

QStringList trimmedNonEmptyStrings(const std::vector<std::string>& values, int* omittedCount) {
    QStringList result;
    int omitted = 0;
    for (const std::string& value : values) {
        const QString trimmed = QString::fromStdString(value).trimmed();
        if (trimmed.isEmpty()) {
            ++omitted;
        } else {
            result.push_back(trimmed);
        }
    }
    if (omittedCount) *omittedCount = omitted;
    return result;
}

QJsonArray jsonStringArray(const QStringList& values) {
    QJsonArray result;
    for (const QString& value : values) result.append(value);
    return result;
}

QString formatDiagnostic(const jsonv2::Diagnostic& diagnostic, const jsonv2::JsonBundle& bundle) {
    QString nodeContext;
    if (diagnostic.file == QStringLiteral("bindings.json")) {
        const QStringList pathParts = diagnostic.path.split(QLatin1Char('/'), QString::SkipEmptyParts);
        if (pathParts.size() >= 2 && pathParts.at(0) == QStringLiteral("bindings")) {
            bool indexOk = false;
            const int index = pathParts.at(1).toInt(&indexOk);
            const QJsonArray bindings = bundle.roots.value(QStringLiteral("bindings.json"))
                                        .value(QStringLiteral("bindings")).toArray();
            if (indexOk && index >= 0 && index < bindings.size()) {
                const QString pointId = bindings.at(index).toObject()
                                            .value(QStringLiteral("pointId")).toString();
                if (!pointId.isEmpty()) nodeContext = QStringLiteral("（节点 %1）").arg(pointId);
            }
        }
    }
    return QStringLiteral("%1%2%3：%4")
        .arg(diagnostic.file, diagnostic.path, nodeContext, diagnostic.message);
}

bool writeJson(const QDir& dir, const QString& name, const QJsonObject& root, QString* error) {
    QSaveFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("无法写入 %1").arg(file.fileName());
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error) *error = QStringLiteral("无法提交 %1").arg(file.fileName());
        return false;
    }
    return true;
}

}  // namespace

ExportResult TxtToJsonExporter::exportMap(const MapData& source,
                                          const QString& parentDirectory,
                                          const TxtJsonExportOptions& options) const {
    ExportResult result;
    QDir parent(parentDirectory);
    if (!parent.exists()) {
        result.error = QStringLiteral("导出父目录不存在：%1").arg(parentDirectory);
        return result;
    }
    bool hasStock = false;
    for (const Station& station : source.stations) hasStock = hasStock || static_cast<bool>(station.carport);
    if (hasStock && (!options.stockLength || !options.stockWidth || !options.stockHeight ||
                     !std::isfinite(*options.stockLength) || !std::isfinite(*options.stockWidth) ||
                     !std::isfinite(*options.stockHeight) || *options.stockLength <= 0.0 ||
                     *options.stockWidth <= 0.0 || *options.stockHeight <= 0.0)) {
        result.error = QStringLiteral("TXT 转 schema_v2 前必须补录库位 geometry 的长度、宽度和高度。");
        return result;
    }

    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    QString finalName = QStringLiteral("json_v2_%1").arg(timestamp);
    int suffix = 1;
    while (parent.exists(finalName)) finalName = QStringLiteral("json_v2_%1_%2").arg(timestamp).arg(suffix++, 2, 10, QLatin1Char('0'));
    QString uuid = QUuid::createUuid().toString();
    uuid.remove(QLatin1Char('{'));
    uuid.remove(QLatin1Char('}'));
    uuid.remove(QLatin1Char('-'));
    const QString tempName = QStringLiteral(".%1_%2.tmp").arg(finalName, uuid);
    if (!parent.mkdir(tempName)) {
        result.error = QStringLiteral("无法创建临时导出目录。");
        return result;
    }
    QDir temp(parent.filePath(tempName));

    QJsonArray nodes;
    std::set<int> validStationIds;
    for (const Station& station : source.stations) {
        validStationIds.insert(station.id);
        const QJsonObject position{{"x", station.pose.position.x}, {"y", station.pose.position.y},
                                   {"z", station.pose.position.z}};
        const QJsonObject quaternion{{"x", station.pose.orientation.x}, {"y", station.pose.orientation.y},
                                     {"z", station.pose.orientation.z}, {"w", station.pose.orientation.w}};
        nodes.append(QJsonObject{{"id", nodeId(station.id)}, {"name", QString::fromStdString(station.name)},
                                 {"position", position}, {"quaternion", quaternion}, {"floor", station.floor}});
    }

    struct PathRef { const Station* from; const OutgoingPath* path; };
    std::vector<PathRef> paths;
    for (const Station& station : source.stations) {
        for (const OutgoingPath& path : station.outgoingPaths) {
            if (validStationIds.count(path.toStationId)) paths.push_back({&station, &path});
        }
    }
    std::vector<bool> consumed(paths.size(), false);
    QJsonArray edges;
    int edgeId = 0;
    for (size_t i = 0; i < paths.size(); ++i) {
        if (consumed[i]) continue;
        const PathRef& current = paths[i];
        bool both = false;
        for (size_t j = i + 1; j < paths.size(); ++j) {
            if (consumed[j]) continue;
            const PathRef& candidate = paths[j];
            if (candidate.from->id == current.path->toStationId &&
                candidate.path->toStationId == current.from->id &&
                candidate.path->type == current.path->type &&
                candidate.path->speed == current.path->speed) {
                consumed[j] = true;
                both = true;
                break;
            }
        }
        QJsonArray types{pathTypeName(current.path->type)};
        const Station* target = source.getStation(current.path->toStationId);
        Q_UNUSED(target);
        const bool noAvoidance = current.path->type == EPathType::NO_AVOID;
        edges.append(QJsonObject{{"id", edgeId++}, {"from", nodeId(current.from->id)},
                                 {"to", nodeId(current.path->toStationId)},
                                 {"type", types}, {"maxSpeed", current.path->speed},
                                 {"direction", both ? QStringLiteral("BOTH") : QStringLiteral("ONE")},
                                 {"avoidance", QJsonObject{{"enabled", !noAvoidance},
                                                            {"left", 0.3}, {"right", 0.3},
                                                            {"front", 1.0}, {"rear", 0.5}}},
                                 {"rotationAllowed", true}});
    }

    QJsonArray bindings;
    for (const Station& station : source.stations) {
        const QString pointId = nodeId(station.id);
        const QString pointName = QString::fromStdString(station.name);
        if (!station.actions.empty()) {
            QJsonObject rule{{"actions", actionArray(station.actions)}};
            bindings.append(QJsonObject{{"pointId", pointId}, {"pointName", pointName},
                                        {"type", QStringLiteral("ACTION")},
                                        {"actionRules", QJsonArray{rule}}});
        }
        if (station.charge) {
            QJsonObject charge{{"pointId", pointId}, {"pointName", pointName},
                               {"type", QStringLiteral("CHARGE")}};
            const QString chargerIp = QString::fromStdString(station.charge->chargerIp).trimmed();
            if (chargerIp.isEmpty()) {
                result.warnings.append(
                    QStringLiteral("节点 %1 未配置 chargerIp，已按 schema_v2 可选字段省略。").arg(pointId));
            } else {
                charge[QStringLiteral("chargerIp")] = chargerIp;
            }
            int omittedVehicleIps = 0;
            const QStringList vehicleIps = trimmedNonEmptyStrings(
                station.charge->vehicleIps, &omittedVehicleIps);
            if (!vehicleIps.isEmpty()) charge[QStringLiteral("boundVehicleIps")] = jsonStringArray(vehicleIps);
            if (omittedVehicleIps > 0) {
                result.warnings.append(QStringLiteral("节点 %1 的 %2 个空白车辆 IP 已省略。")
                                           .arg(pointId).arg(omittedVehicleIps));
            }
            bindings.append(charge);
        }
        if (station.stop) {
            QJsonObject stop{{"pointId", pointId}, {"pointName", pointName},
                             {"type", QStringLiteral("STOP")}};
            int omittedVehicleIps = 0;
            const QStringList vehicleIps = trimmedNonEmptyStrings(
                station.stop->vehicleIps, &omittedVehicleIps);
            if (!vehicleIps.isEmpty()) stop[QStringLiteral("boundVehicleIps")] = jsonStringArray(vehicleIps);
            if (omittedVehicleIps > 0) {
                result.warnings.append(QStringLiteral("节点 %1 的 %2 个空白车辆 IP 已省略。")
                                           .arg(pointId).arg(omittedVehicleIps));
            }
            bindings.append(stop);
        }
        if (station.wait) {
            bindings.append(QJsonObject{{"pointId", pointId}, {"pointName", pointName},
                                        {"type", QStringLiteral("WAIT")},
                                        {"walkRequest", station.wait->walkRequest}});
        }
        auto appendDetectModules = [&](const std::vector<ModuleBind>& modules,
                                       int request, int actionType, int actionMode) {
            QJsonArray jsonModules;
            for (const ModuleBind& module : modules) {
                jsonModules.append(QJsonObject{{"code", QString::fromStdString(module.code)},
                                               {"type", moduleTypeName(module.type, false)}});
            }
            bindings.append(QJsonObject{{"pointId", pointId}, {"pointName", pointName},
                {"type", QStringLiteral("DETECT")}, {"modules", jsonModules}, {"enabled", request == 0},
                {"actionType", actionType}, {"actionMode", actionMode}});
        };
        if (station.detect) appendDetectModules(station.detect->modules,
                                                station.detect->request, station.detect->actionType,
                                                station.detect->cmd);
        if (station.connect) {
            QJsonArray jsonModules;
            for (const ModuleBind& module : station.connect->modules) {
                QJsonObject jsonModule{{"code", QString::fromStdString(module.code)},
                                       {"type", moduleTypeName(module.type, true)}};
                if (jsonModule.value("type").toString() == QStringLiteral("elevator"))
                    jsonModule[QStringLiteral("connectRole")] = QStringLiteral("elevator_hall");
                jsonModules.append(jsonModule);
            }
            if (jsonModules.isEmpty()) {
                jsonModules.append(QJsonObject{{"code", QStringLiteral("module_1")},
                                               {"type", QStringLiteral("custom")}});
            }
            bindings.append(QJsonObject{{"pointId", pointId}, {"pointName", pointName},
                                        {"type", QStringLiteral("CONNECT")},
                                        {"modules", jsonModules}});
        }
        if (station.carport) {
            QJsonObject stock{{"shelfName", QString::fromStdString(station.carport->name)},
                              {"shelfCode", QString::fromStdString(station.carport->code.empty()
                                                  ? station.carport->name : station.carport->code)}};
            const QJsonObject geometry{
                {"shape", QStringLiteral("box")},
                {"size", QJsonObject{{"x", *options.stockLength},
                                      {"y", *options.stockWidth},
                                      {"z", *options.stockHeight}}},
                {"pose", QJsonObject{
                    {"position", QJsonObject{{"x", options.stockPoseX},
                                               {"y", options.stockPoseY},
                                               {"z", options.stockPoseZ}}},
                    {"yaw", options.stockPoseYaw}}}};
            QJsonObject binding{{"pointId", pointId}, {"pointName", pointName},
                                {"type", QStringLiteral("STOCK")}, {"geometry", geometry},
                                {"stockProperties", stock}};
            QJsonArray linkedActions;
            for (const LinkedAction& link : station.linkedActions) {
                if (!validStationIds.count(link.actionStationId)) {
                    result.warnings.append(QStringLiteral("库位 %1 的动作点 %2 不存在，已跳过。")
                                               .arg(pointId).arg(link.actionStationId));
                    continue;
                }
                linkedActions.append(QJsonObject{{"pointId", nodeId(link.actionStationId)},
                                                 {"actionIndex", link.actionIndex}});
            }
            if (!linkedActions.isEmpty()) binding[QStringLiteral("linkedActions")] = linkedActions;
            bindings.append(binding);
        }
    }

    struct RegionGroup {
        QString name;
        ERegionType type = ERegionType::NODE;
        QJsonArray nodes;
    };
    std::map<int, RegionGroup> regions;
    for (const Station& station : source.stations) {
        for (const RegionInfo& region : station.regions) {
            RegionGroup& group = regions[region.regionId];
            group.name = QString::fromStdString(region.name);
            group.type = region.type;
            group.nodes.append(nodeId(station.id));
        }
    }
    QJsonArray zones;
    for (const auto& entry : regions) {
        QJsonObject member{{"type", QStringLiteral("node_group")},
                           {"name", entry.second.name}, {"nodes", entry.second.nodes}};
        QJsonObject properties{{"legacyRegionId", entry.first},
                               {"legacyRegionType", QString::fromStdString(
                                    EnumHelper::regionTypeToString(entry.second.type))}};
        zones.append(QJsonObject{{"id", QStringLiteral("ZONE_%1").arg(entry.first)},
                                 {"name", entry.second.name},
                                 {"type", zoneTypeName(entry.second.type)},
                                 {"members", QJsonArray{member}},
                                 {"subTypes", QJsonArray{zoneSubTypeName(entry.second.type)}},
                                 {"properties", properties}});
    }

    QJsonObject meta{{"map_id", QStringLiteral("MAP%1").arg(source.version)},
                     {"version", QString::number(source.version)},
                     {"name", QString::fromStdString(source.mapName)},
                     {"updated", QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd"))},
                     {"coordinateSystem", QJsonObject{{"type", QStringLiteral("右手坐标系")},
                                                       {"unit", QStringLiteral("米")}}},
                     {"summary", QJsonObject{{"nodeCount", nodes.size()}, {"edgeCount", edges.size()},
                                              {"zoneCount", zones.size()}, {"landmarkCount", 0}}}};

    jsonv2::JsonBundle bundle;
    bundle.roots[QStringLiteral("meta.json")] = meta;
    bundle.roots[QStringLiteral("nodes.json")] = QJsonObject{{"nodes", nodes}};
    bundle.roots[QStringLiteral("edges.json")] = QJsonObject{{"edges", edges}};
    bundle.roots[QStringLiteral("bindings.json")] = QJsonObject{{"bindings", bindings}};
    bundle.roots[QStringLiteral("zones.json")] = QJsonObject{{"zones", zones}};
    bundle.roots[QStringLiteral("landmarks.json")] = QJsonObject{{"landmarks", QJsonArray()}};
    for (const jsonv2::Diagnostic& diagnostic : jsonv2::JsonMapValidator::validate(bundle)) {
        if (diagnostic.severity != jsonv2::DiagnosticSeverity::Error) continue;
        result.errors.append(formatDiagnostic(diagnostic, bundle));
    }
    if (!result.errors.isEmpty()) {
        temp.removeRecursively();
        result.error = QStringLiteral("生成的 schema_v2 地图校验失败：\n%1")
                           .arg(result.errors.join(QLatin1Char('\n')));
        return result;
    }

    QString writeError;
    const bool written = writeJson(temp, "meta.json", bundle.roots.value("meta.json"), &writeError) &&
                         writeJson(temp, "nodes.json", bundle.roots.value("nodes.json"), &writeError) &&
                         writeJson(temp, "edges.json", bundle.roots.value("edges.json"), &writeError) &&
                         writeJson(temp, "bindings.json", bundle.roots.value("bindings.json"), &writeError) &&
                         writeJson(temp, "zones.json", bundle.roots.value("zones.json"), &writeError) &&
                         writeJson(temp, "landmarks.json", bundle.roots.value("landmarks.json"), &writeError);
    if (!written) {
        temp.removeRecursively();
        result.error = writeError;
        return result;
    }
    if (!parent.rename(tempName, finalName)) {
        temp.removeRecursively();
        result.error = QStringLiteral("无法提交导出目录。");
        return result;
    }
    result.success = true;
    result.outputDirectory = parent.filePath(finalName);
    return result;
}

}  // namespace forklift_nav
