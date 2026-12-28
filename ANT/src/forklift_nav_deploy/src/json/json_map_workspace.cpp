#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/json/json_durable_io.h"
#include "forklift_nav_deploy/json/json_edge_types.h"

#include <cmath>
#include <memory>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSet>
#include <QUndoCommand>

namespace forklift_nav {
namespace jsonv2 {

namespace {

const QString kMeta = QStringLiteral("meta.json");
const QString kNodes = QStringLiteral("nodes.json");
const QString kEdges = QStringLiteral("edges.json");
const QString kBindings = QStringLiteral("bindings.json");
const QString kZones = QStringLiteral("zones.json");
const QString kLandmarks = QStringLiteral("landmarks.json");

QString idString(const QJsonValue& value) {
    if (value.isString() && !value.toString().isEmpty()) return QStringLiteral("s:") + value.toString();
    if (value.isDouble() && std::floor(value.toDouble()) == value.toDouble() &&
        value.toDouble() >= 0.0)
        return QStringLiteral("i:") + QString::number(static_cast<qint64>(value.toDouble()));
    return QString();
}

bool hasNumberMembers(const QJsonObject& object, const QStringList& members) {
    for (const QString& member : members) {
        if (!object.value(member).isDouble()) return false;
    }
    return true;
}

bool isInteger(const QJsonValue& value) {
    return value.isDouble() && std::floor(value.toDouble()) == value.toDouble();
}

bool isStringArray(const QJsonValue& value) {
    if (!value.isArray()) return false;
    for (const QJsonValue& item : value.toArray()) {
        if (!item.isString()) return false;
    }
    return true;
}

QJsonObject defaultGeometry() {
    return QJsonObject{
        {"shape", QStringLiteral("box")},
        {"size", QJsonObject{{"x", 1.0}, {"y", 1.0}, {"z", 1.0}}},
        {"pose", QJsonObject{
            {"position", QJsonObject{{"x", 0.0}, {"y", 0.0}, {"z", 0.0}}},
            {"yaw", 0.0}}}};
}

QJsonObject normalizedGeometry(const QJsonValue& value) {
    if (!value.isObject()) return defaultGeometry();

    QJsonObject geometry = value.toObject();
    const QJsonObject size = geometry.value("size").toObject();
    if (!size.value("x").isDouble() || size.value("x").toDouble() <= 0.0 ||
        !size.value("y").isDouble() || size.value("y").toDouble() <= 0.0 ||
        !size.value("z").isDouble() || size.value("z").toDouble() <= 0.0) {
        return defaultGeometry();
    }
    geometry["shape"] = QStringLiteral("box");
    geometry["size"] = size;

    QJsonObject pose = geometry.value("pose").toObject();
    QJsonObject position = pose.value("position").toObject();
    for (const QString& axis : {QStringLiteral("x"), QStringLiteral("y"),
                                QStringLiteral("z")}) {
        if (!position.value(axis).isDouble()) position[axis] = 0.0;
    }
    pose["position"] = position;
    if (!pose.value("yaw").isDouble()) pose["yaw"] = 0.0;
    geometry["pose"] = pose;
    return geometry;
}

void normalizeLegacyBundle(JsonBundle* bundle) {
    if (!bundle) return;

    QJsonObject meta = bundle->roots.value(kMeta);
    QJsonObject coordinateSystem = meta.value("coordinateSystem").toObject();
    if (!coordinateSystem.value("type").isString())
        coordinateSystem["type"] = QStringLiteral("右手坐标系");
    if (!coordinateSystem.value("unit").isString())
        coordinateSystem["unit"] = QStringLiteral("米");
    meta["coordinateSystem"] = coordinateSystem;
    if (!meta.value("map_id").isString() && meta.value("mapId").isString())
        meta["map_id"] = meta.value("mapId");
    meta.remove("mapId");
    meta.remove("schemaVersion");
    bundle->roots[kMeta] = meta;

    QJsonObject bindingsRoot = bundle->roots.value(kBindings);
    QJsonArray bindings = bindingsRoot.value("bindings").toArray();
    for (int index = 0; index < bindings.size(); ++index) {
        if (!bindings.at(index).isObject()) continue;
        QJsonObject binding = bindings.at(index).toObject();
        const QString type = binding.value("type").toString();
        if (type == QStringLiteral("ACTION") || type == QStringLiteral("PRE_POINT")) {
            const QJsonArray legacyActions = binding.value("actions").toArray();
            QJsonArray rules = binding.value("actionRules").toArray();
            if (!legacyActions.isEmpty() && rules.isEmpty()) {
                rules.append(QJsonObject{{"actions", legacyActions}});
                binding["actionRules"] = rules;
            }
            binding.remove("actions");
        } else if (type == QStringLiteral("STOCK")) {
            QJsonObject stock = binding.value("stockProperties").toObject();
            const QJsonObject existingGeometry = binding.value("geometry").toObject();
            if (existingGeometry.isEmpty() && stock.value("length").isDouble() &&
                stock.value("width").isDouble() && stock.value("height").isDouble() &&
                stock.value("length").toDouble() > 0.0 && stock.value("width").toDouble() > 0.0 &&
                stock.value("height").toDouble() > 0.0) {
                QJsonObject geometry = defaultGeometry();
                geometry["size"] = QJsonObject{{"x", stock.value("length").toDouble()},
                                                 {"y", stock.value("width").toDouble()},
                                                 {"z", stock.value("height").toDouble()}};
                binding["geometry"] = geometry;
            }
            binding.remove("actions");
            for (const QString& field : {QStringLiteral("length"), QStringLiteral("width"),
                                         QStringLiteral("height"), QStringLiteral("passageWidth"),
                                         QStringLiteral("legacyActions"), QStringLiteral("legacyGeometry")}) {
                stock.remove(field);
            }
            binding["stockProperties"] = stock;
            binding["geometry"] = normalizedGeometry(binding.value("geometry"));
        } else if (type == QStringLiteral("CONNECT")) {
            binding.remove("actions");
            binding.remove("actionRules");
            binding.remove("actionType");
            binding.remove("actionMode");
        }
        bindings.replace(index, binding);
    }
    bindingsRoot["bindings"] = bindings;
    bundle->roots[kBindings] = bindingsRoot;
}

bool samePoint(const JsonPoint& first, const JsonPoint& second) {
    return first.x == second.x && first.y == second.y && first.z == second.z;
}

bool sameQuaternion(const JsonQuaternion& first, const JsonQuaternion& second) {
    return first.x == second.x && first.y == second.y &&
           first.z == second.z && first.w == second.w;
}

bool sameNodeTransform(const JsonNode& first, const JsonNode& second) {
    return first.id == second.id && samePoint(first.position, second.position) &&
           sameQuaternion(first.quaternion, second.quaternion);
}

bool sameCurveGeometry(const JsonEdge& first, const JsonEdge& second) {
    if (first.id != second.id || first.from != second.from || first.to != second.to ||
        first.curve.has_value() != second.curve.has_value()) {
        return false;
    }
    if (!first.curve) return true;
    if (first.curve->sampleDistance != second.curve->sampleDistance ||
        first.curve->controlPoints.size() != second.curve->controlPoints.size()) {
        return false;
    }
    for (int index = 0; index < first.curve->controlPoints.size(); ++index) {
        if (!samePoint(first.curve->controlPoints.at(index),
                       second.curve->controlPoints.at(index))) {
            return false;
        }
    }
    return true;
}

class ReplaceDocumentCommand : public QUndoCommand {
public:
    ReplaceDocumentCommand(JsonMapWorkspace* workspace,
                           const JsonMapDocument& before,
                           const JsonMapDocument& after,
                           const QString& text,
                           const QString& mergeKey)
        : workspace_(workspace), before_(before), after_(after), mergeKey_(mergeKey) {
        setText(text);
    }

    void undo() override { workspace_->applyDocument(before_); }
    void redo() override { workspace_->applyDocument(after_); }
    int id() const override { return mergeKey_.isEmpty() ? -1 : 1; }
    bool mergeWith(const QUndoCommand* other) override {
        const auto* command = dynamic_cast<const ReplaceDocumentCommand*>(other);
        if (!command || mergeKey_.isEmpty() || command->mergeKey_ != mergeKey_) return false;
        after_ = command->after_;
        return true;
    }

private:
    JsonMapWorkspace* workspace_;
    JsonMapDocument before_;
    JsonMapDocument after_;
    QString mergeKey_;
};

}  // namespace

class UpdateDocumentRecordsCommand : public QUndoCommand {
public:
    UpdateDocumentRecordsCommand(JsonMapWorkspace* workspace,
                                 const QVector<int>& nodeIndices,
                                 const QVector<JsonNode>& beforeNodes,
                                 const QVector<JsonNode>& afterNodes,
                                 const QVector<int>& edgeIndices,
                                 const QVector<JsonEdge>& beforeEdges,
                                 const QVector<JsonEdge>& afterEdges,
                                 const QString& text,
                                 const QString& mergeKey)
        : workspace_(workspace), nodeIndices_(nodeIndices), beforeNodes_(beforeNodes),
          afterNodes_(afterNodes), edgeIndices_(edgeIndices), beforeEdges_(beforeEdges),
          afterEdges_(afterEdges), mergeKey_(mergeKey) {
        setText(text);
    }

    void undo() override {
        workspace_->applyRecordChanges(
            nodeIndices_, beforeNodes_, edgeIndices_, beforeEdges_);
    }

    void redo() override {
        workspace_->applyRecordChanges(
            nodeIndices_, afterNodes_, edgeIndices_, afterEdges_);
    }

    int id() const override { return mergeKey_.isEmpty() ? -1 : 2; }

    bool mergeWith(const QUndoCommand* other) override {
        const auto* command = dynamic_cast<const UpdateDocumentRecordsCommand*>(other);
        if (!command || mergeKey_.isEmpty() || command->mergeKey_ != mergeKey_ ||
            command->nodeIndices_ != nodeIndices_ || command->edgeIndices_ != edgeIndices_) {
            return false;
        }
        afterNodes_ = command->afterNodes_;
        afterEdges_ = command->afterEdges_;
        return true;
    }

private:
    JsonMapWorkspace* workspace_;
    QVector<int> nodeIndices_;
    QVector<JsonNode> beforeNodes_;
    QVector<JsonNode> afterNodes_;
    QVector<int> edgeIndices_;
    QVector<JsonEdge> beforeEdges_;
    QVector<JsonEdge> afterEdges_;
    QString mergeKey_;
};

JsonMapWorkspace::JsonMapWorkspace(QObject* parent) : QObject(parent) {
    undoStack_.setUndoLimit(kDefaultUndoLimit);
}

QStringList JsonMapWorkspace::fileNames() {
    return {kMeta, kNodes, kEdges, kBindings, kZones, kLandmarks};
}

JsonBundle JsonMapWorkspace::emptyBundle() {
    JsonBundle bundle;
    QJsonObject meta;
    meta["version"] = QStringLiteral("1.0");
    meta["name"] = QStringLiteral("未命名地图");
    meta["coordinateSystem"] = QJsonObject{{"type", QStringLiteral("右手坐标系")},
                                             {"unit", QStringLiteral("米")}};
    meta["summary"] = QJsonObject{{"nodeCount", 0}, {"edgeCount", 0},
                                   {"zoneCount", 0}, {"landmarkCount", 0}};
    bundle.roots[kMeta] = meta;
    bundle.roots[kNodes] = QJsonObject{{"nodes", QJsonArray()}};
    bundle.roots[kEdges] = QJsonObject{{"edges", QJsonArray()}};
    bundle.roots[kBindings] = QJsonObject{{"bindings", QJsonArray()}};
    bundle.roots[kZones] = QJsonObject{{"zones", QJsonArray()}};
    bundle.roots[kLandmarks] = QJsonObject{{"landmarks", QJsonArray()}};
    return bundle;
}

JsonMapDocument JsonMapWorkspace::emptyDocument() {
    return JsonMapCodec::decode(emptyBundle());
}

void JsonMapWorkspace::ensureBindingRowIds(JsonBundle* bundle, const JsonBundle* previous) {
    if (!bundle) return;
    const QJsonArray bindings = bundle->roots.value(kBindings).value("bindings").toArray();
    if (bundle->bindingRowIds.size() == bindings.size()) {
        bool complete = true;
        for (const QUuid& id : bundle->bindingRowIds) complete = complete && !id.isNull();
        if (complete) return;
    }

    QVector<QUuid> ids(bindings.size());
    if (previous) {
        const QJsonArray oldBindings = previous->roots.value(kBindings).value("bindings").toArray();
        QVector<bool> used(oldBindings.size(), false);
        for (int i = 0; i < bindings.size(); ++i) {
            for (int oldIndex = 0; oldIndex < oldBindings.size(); ++oldIndex) {
                if (used.at(oldIndex) || oldBindings.at(oldIndex) != bindings.at(i)) continue;
                if (oldIndex < previous->bindingRowIds.size()) ids[i] = previous->bindingRowIds.at(oldIndex);
                used[oldIndex] = true;
                break;
            }
        }
    }
    for (QUuid& id : ids) {
        if (id.isNull()) id = QUuid::createUuid();
    }
    bundle->bindingRowIds = ids;
}

void JsonMapWorkspace::normalizeDocument(JsonMapDocument* document) {
    if (!document) return;
    document->missingFiles.clear();
    QMap<QString, QString> nodeNames;
    for (const JsonNode& node : document->nodes) nodeNames[node.id] = node.name;
    for (JsonBinding& binding : document->bindings) {
        if (binding.rowId.isNull()) binding.rowId = QUuid::createUuid();
        if (nodeNames.contains(binding.pointId))
            binding.pointName = nodeNames.value(binding.pointId);
    }
}

JsonBundle JsonMapWorkspace::bundle() const {
    if (!bundleCacheValid_) {
        cachedBundle_ = JsonMapCodec::encode(document_);
        bundleCacheValid_ = true;
    }
    return cachedBundle_;
}

JsonBundle JsonMapWorkspace::savedBundle() const {
    return hasSavedDocument_ ? JsonMapCodec::encode(savedDocument_) : JsonBundle();
}

QVector<QUuid> JsonMapWorkspace::bindingRowIds() const {
    QVector<QUuid> result;
    result.reserve(document_.bindings.size());
    for (const JsonBinding& binding : document_.bindings) result.push_back(binding.rowId);
    return result;
}

bool JsonMapWorkspace::isDirty() const {
    if (!hasDocument_) return false;
    return !undoStack_.isClean();
}

bool JsonMapWorkspace::hasErrors() const {
    for (const Diagnostic& diagnostic : diagnostics_) {
        if (diagnostic.severity == DiagnosticSeverity::Error) return true;
    }
    return false;
}

void JsonMapWorkspace::newDocument() {
    document_ = emptyDocument();
    savedDocument_ = JsonMapDocument();
    hasSavedDocument_ = false;
    currentDirectory_.clear();
    diskSnapshot_.clear();
    hasDocument_ = true;
    invalidateBundleCache();
    undoStack_.clear();
    validate();
    emit changed();
}

QVector<QByteArray> JsonMapWorkspace::readRawFiles(const QString& directory) {
    QVector<QByteArray> result;
    result.reserve(fileNames().size());
    const QDir dir(directory);
    for (const QString& fileName : fileNames()) {
        QFile file(dir.filePath(fileName));
        result.push_back(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray());
    }
    return result;
}

bool JsonMapWorkspace::readBundle(const QString& directory,
                                  JsonBundle* output,
                                  QString* errorMessage) const {
    if (!output) return false;
    JsonBundle result = emptyBundle();
    QDir dir(directory);
    if (!dir.exists()) {
        if (errorMessage) *errorMessage = QStringLiteral("目录不存在：%1").arg(directory);
        return false;
    }

    for (const QString& fileName : fileNames()) {
        QFile file(dir.filePath(fileName));
        if (!file.exists()) {
            result.missingFiles.push_back(fileName);
            continue;
        }
        if (!file.open(QIODevice::ReadOnly)) {
            if (errorMessage) *errorMessage = QStringLiteral("无法读取：%1").arg(file.fileName());
            return false;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("%1 语法错误：%2")
                                    .arg(fileName, parseError.errorString());
            }
            return false;
        }
        result.roots[fileName] = document.object();
    }
    *output = result;
    return true;
}

bool JsonMapWorkspace::loadDirectory(const QString& directory, QString* errorMessage) {
    QStringList recoveryNotes;
    QString recoveryError;
    const bool recoveryComplete =
        recoverInterruptedSave(directory, fileNames(), &recoveryNotes, &recoveryError);
    if (!recoveryComplete) {
        qWarning().noquote() << "JsonMapWorkspace: 恢复中断的保存失败：" << recoveryError;
    }
    for (const QString& note : recoveryNotes) {
        qWarning().noquote() << "JsonMapWorkspace:" << note;
    }

    JsonBundle loaded;
    if (!readBundle(directory, &loaded, errorMessage)) return false;
    // Only a completed recovery proves the files on disk are authoritative;
    // otherwise the backups are the last remaining copy and must be kept.
    if (recoveryComplete) cleanupSaveArtifacts(directory, fileNames());
    normalizeLegacyBundle(&loaded);
    ensureBindingRowIds(&loaded);
    document_ = JsonMapCodec::decode(loaded);
    savedDocument_ = document_;
    hasSavedDocument_ = true;
    currentDirectory_ = QDir(directory).absolutePath();
    diskSnapshot_ = readRawFiles(currentDirectory_);
    hasDocument_ = true;
    invalidateBundleCache();
    undoStack_.clear();
    validate();
    emit changed();
    if (!recoveryNotes.isEmpty()) emit recovered(recoveryNotes);
    return true;
}

void JsonMapWorkspace::replaceBundle(const JsonBundle& bundle, const QString& commandText,
                                     const QString& mergeKey) {
    JsonBundle adjusted = bundle;
    normalizeLegacyBundle(&adjusted);
    const JsonBundle previous = this->bundle();
    ensureBindingRowIds(&adjusted, &previous);
    replaceDocument(JsonMapCodec::decode(adjusted), commandText, mergeKey);
}

void JsonMapWorkspace::applyBundle(const JsonBundle& bundle) {
    JsonBundle adjusted = bundle;
    normalizeLegacyBundle(&adjusted);
    const JsonBundle previous = this->bundle();
    ensureBindingRowIds(&adjusted, &previous);
    applyDocument(JsonMapCodec::decode(adjusted));
}

void JsonMapWorkspace::replaceDocument(const JsonMapDocument& document,
                                       const QString& commandText,
                                       const QString& mergeKey) {
    JsonMapDocument adjusted = document;
    normalizeDocument(&adjusted);
    if (JsonMapCodec::encode(adjusted) == bundle()) return;
    auto command = std::make_unique<ReplaceDocumentCommand>(
        this, document_, adjusted, commandText, mergeKey);
    undoStack_.push(command.release());
}

void JsonMapWorkspace::replaceNodeTransforms(const JsonMapDocument& document,
                                             const QStringList& nodeIds,
                                             const QString& commandText,
                                             const QString& mergeKey) {
    if (nodeIds.isEmpty()) return;
    QSet<QString> selectedNodeIds;
    for (const QString& nodeId : nodeIds) selectedNodeIds.insert(nodeId);
    const QMap<QString, int> beforeIndex = document_.nodeIndex();
    const QMap<QString, int> afterIndex = document.nodeIndex();
    QVector<int> nodeIndices;
    QVector<JsonNode> beforeNodes;
    QVector<JsonNode> afterNodes;
    for (const QString& nodeId : nodeIds) {
        const int before = beforeIndex.value(nodeId, -1);
        const int after = afterIndex.value(nodeId, -1);
        if (before < 0 || after < 0 || before != after ||
            sameNodeTransform(document_.nodes.at(before), document.nodes.at(after))) {
            continue;
        }
        nodeIndices.push_back(before);
        beforeNodes.push_back(document_.nodes.at(before));
        afterNodes.push_back(document.nodes.at(after));
    }

    QVector<int> edgeIndices;
    QVector<JsonEdge> beforeEdges;
    QVector<JsonEdge> afterEdges;
    if (document_.edges.size() == document.edges.size()) {
        for (int index = 0; index < document_.edges.size(); ++index) {
            const JsonEdge& before = document_.edges.at(index);
            const JsonEdge& after = document.edges.at(index);
            if (!selectedNodeIds.contains(before.from) ||
                !selectedNodeIds.contains(before.to)) {
                continue;
            }
            if (sameCurveGeometry(before, after)) continue;
            edgeIndices.push_back(index);
            beforeEdges.push_back(before);
            afterEdges.push_back(after);
        }
    }
    if (nodeIndices.isEmpty() && edgeIndices.isEmpty()) return;
    auto command = std::make_unique<UpdateDocumentRecordsCommand>(
        this, nodeIndices, beforeNodes, afterNodes,
        edgeIndices, beforeEdges, afterEdges, commandText, mergeKey);
    undoStack_.push(command.release());
}

void JsonMapWorkspace::replaceEdge(int edgeIndex, const JsonEdge& edge,
                                   const QString& commandText,
                                   const QString& mergeKey) {
    if (edgeIndex < 0 || edgeIndex >= document_.edges.size()) return;
    const JsonEdge& before = document_.edges.at(edgeIndex);
    if (JsonMapCodec::encodeEdge(before) == JsonMapCodec::encodeEdge(edge)) return;
    auto command = std::make_unique<UpdateDocumentRecordsCommand>(
        this, QVector<int>(), QVector<JsonNode>(), QVector<JsonNode>(),
        QVector<int>{edgeIndex}, QVector<JsonEdge>{before}, QVector<JsonEdge>{edge},
        commandText, mergeKey);
    undoStack_.push(command.release());
}

void JsonMapWorkspace::applyDocument(const JsonMapDocument& document) {
    document_ = document;
    QMap<QString, QString> nodeNames;
    for (const JsonNode& node : document_.nodes) nodeNames[node.id] = node.name;
    for (JsonBinding& binding : document_.bindings) {
        if (binding.rowId.isNull()) binding.rowId = QUuid::createUuid();
        if (nodeNames.contains(binding.pointId))
            binding.pointName = nodeNames.value(binding.pointId);
    }
    hasDocument_ = true;
    invalidateBundleCache();
    validate();
    emit changed();
}

void JsonMapWorkspace::applyRecordChanges(const QVector<int>& nodeIndices,
                                          const QVector<JsonNode>& nodes,
                                          const QVector<int>& edgeIndices,
                                          const QVector<JsonEdge>& edges) {
    if (nodeIndices.size() != nodes.size() || edgeIndices.size() != edges.size()) return;
    for (int offset = 0; offset < nodeIndices.size(); ++offset) {
        const int index = nodeIndices.at(offset);
        if (index >= 0 && index < document_.nodes.size()) document_.nodes[index] = nodes.at(offset);
    }
    for (int offset = 0; offset < edgeIndices.size(); ++offset) {
        const int index = edgeIndices.at(offset);
        if (index >= 0 && index < document_.edges.size()) document_.edges[index] = edges.at(offset);
    }
    hasDocument_ = true;
    invalidateBundleCache();
    validate();
    emit changed();
}

void JsonMapWorkspace::invalidateBundleCache() {
    bundleCacheValid_ = false;
    cachedBundle_ = JsonBundle();
}

void JsonMapWorkspace::discardChanges() {
    if (!hasDocument_) return;
    if (!hasSavedDocument_) {
        document_ = emptyDocument();
        hasDocument_ = false;
        currentDirectory_.clear();
        diskSnapshot_.clear();
    } else {
        document_ = savedDocument_;
    }
    invalidateBundleCache();
    undoStack_.clear();
    validate();
    emit changed();
}

void JsonMapWorkspace::updateDerivedMeta(JsonMapDocument* document) const {
    if (!document) return;
    document->meta.updated = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd"));
}

bool JsonMapWorkspace::writeDocument(const QString& directory,
                                     JsonMapDocument document,
                                     bool skipIfUnchanged,
                                     QString* errorMessage) {
    if (!document.missingFiles.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("地图仍缺少协议文件：%1；请先确认补全后再保存。")
                                .arg(document.missingFiles.join(QStringLiteral(", ")));
        }
        return false;
    }
    QDir dir(directory);
    if (!dir.exists() && !QDir().mkpath(directory)) {
        if (errorMessage) *errorMessage = QStringLiteral("无法创建目录：%1").arg(directory);
        return false;
    }
    normalizeDocument(&document);

    // Saving an unchanged document must not touch the files. This keeps the
    // previous complete version on disk and removes the power-loss window for
    // the common "open, look around, save" case.
    if (skipIfUnchanged && hasSavedDocument_ &&
        dir.absolutePath() == currentDirectory_) {
        const JsonBundle candidate = JsonMapCodec::encode(document);
        // The unchanged check must also trust the disk: if the files were
        // replaced by someone else, saving has to write our version again.
        if (candidate.roots == JsonMapCodec::encode(savedDocument_).roots &&
            readRawFiles(dir.absolutePath()) == diskSnapshot_) {
            undoStack_.setClean();
            validate();
            emit saved(currentDirectory_);
            emit changed();
            return true;
        }
    }

    updateDerivedMeta(&document);
    const JsonBundle bundle = JsonMapCodec::encode(document);
    const QVector<Diagnostic> writeDiagnostics = JsonMapValidator::validate(bundle);
    (void)writeDiagnostics;

    QVector<DurableFile> files;
    files.reserve(fileNames().size());
    for (const QString& fileName : fileNames()) {
        files.push_back({fileName,
                         QJsonDocument(bundle.roots.value(fileName))
                             .toJson(QJsonDocument::Indented)});
    }
    QString writeError;
    if (!writeFilesDurably(dir.absolutePath(), files, &writeError)) {
        if (errorMessage) *errorMessage = writeError;
        return false;
    }

    document_ = document;
    savedDocument_ = document;
    hasSavedDocument_ = true;
    currentDirectory_ = dir.absolutePath();
    diskSnapshot_ = readRawFiles(currentDirectory_);
    cachedBundle_ = bundle;
    bundleCacheValid_ = true;
    undoStack_.setClean();
    validate();
    emit saved(currentDirectory_);
    emit changed();
    return true;
}

bool JsonMapWorkspace::save(QString* errorMessage) {
    if (currentDirectory_.isEmpty()) {
        if (errorMessage) *errorMessage = QStringLiteral("尚未选择保存目录。");
        return false;
    }
    return writeDocument(currentDirectory_, document_, true, errorMessage);
}

bool JsonMapWorkspace::saveAs(const QString& directory, QString* errorMessage) {
    if (directory.isEmpty()) return false;
    return writeDocument(directory, document_, false, errorMessage);
}

QVector<Diagnostic> JsonMapValidator::validate(const JsonBundle& bundle) {
    QVector<Diagnostic> diagnostics;
    auto error = [&diagnostics](const QString& file, const QString& path, const QString& message) {
        diagnostics.push_back({DiagnosticSeverity::Error, file, path, message});
    };
    auto warning = [&diagnostics](const QString& file, const QString& path, const QString& message) {
        diagnostics.push_back({DiagnosticSeverity::Warning, file, path, message});
    };

    for (const QString& file : bundle.missingFiles) {
        error(file, QString(), QStringLiteral("文件缺失；编辑并确认补全内容后才能保存"));
    }

    const QJsonObject meta = bundle.roots.value(kMeta);
    if (meta.contains("mapId")) error(kMeta, "/mapId", QStringLiteral("已淘汰，请使用 map_id"));
    if (meta.contains("schemaVersion")) error(kMeta, "/schemaVersion", QStringLiteral("不是 schema_v2 字段"));
    if (meta.contains("map_id") && !meta.value("map_id").isString())
        error(kMeta, "/map_id", QStringLiteral("必须是字符串"));
    if (!meta.value("version").isString()) error(kMeta, "/version", QStringLiteral("必须是字符串"));
    if (!meta.value("name").isString()) error(kMeta, "/name", QStringLiteral("必须是字符串"));
    if (!meta.value("coordinateSystem").isObject()) {
        error(kMeta, "/coordinateSystem", QStringLiteral("必须是对象"));
    } else {
        const QJsonObject coordinateSystem = meta.value("coordinateSystem").toObject();
        if (!coordinateSystem.value("type").isString() ||
            !coordinateSystem.value("unit").isString())
            error(kMeta, "/coordinateSystem", QStringLiteral("必须包含字符串 type/unit"));
    }
    const QJsonObject summary = meta.value("summary").toObject();
    for (const QString& field : {QStringLiteral("nodeCount"), QStringLiteral("edgeCount"),
                                 QStringLiteral("zoneCount"), QStringLiteral("landmarkCount")}) {
        if (!isInteger(summary.value(field)) || summary.value(field).toInt() < 0)
            error(kMeta, "/summary/" + field, QStringLiteral("必须是非负整数"));
    }

    const QJsonValue nodesValue = bundle.roots.value(kNodes).value("nodes");
    if (!nodesValue.isArray()) error(kNodes, "/nodes", QStringLiteral("必须是数组"));
    const QJsonArray nodes = nodesValue.toArray();
    QSet<QString> nodeIds;
    for (int i = 0; i < nodes.size(); ++i) {
        const QString path = QStringLiteral("/nodes/%1").arg(i);
        if (!nodes.at(i).isObject()) { error(kNodes, path, QStringLiteral("必须是对象")); continue; }
        const QJsonObject node = nodes.at(i).toObject();
        const QString id = node.value("id").toString();
        if (id.isEmpty()) error(kNodes, path + "/id", QStringLiteral("必须是非空字符串"));
        else if (nodeIds.contains(id)) error(kNodes, path + "/id", QStringLiteral("节点 ID 重复"));
        else nodeIds.insert(id);
        if (!node.value("name").isString()) error(kNodes, path + "/name", QStringLiteral("必须是字符串"));
        if (!node.value("position").isObject() ||
            !hasNumberMembers(node.value("position").toObject(), {"x", "y", "z"}))
            error(kNodes, path + "/position", QStringLiteral("必须包含数字 x/y/z"));
        if (!node.value("quaternion").isObject() ||
            !hasNumberMembers(node.value("quaternion").toObject(), {"x", "y", "z", "w"}))
            error(kNodes, path + "/quaternion", QStringLiteral("必须包含数字 x/y/z/w"));
        else {
            const QJsonObject quaternion = node.value("quaternion").toObject();
            const double normSquared = quaternion.value("x").toDouble() * quaternion.value("x").toDouble() +
                                       quaternion.value("y").toDouble() * quaternion.value("y").toDouble() +
                                       quaternion.value("z").toDouble() * quaternion.value("z").toDouble() +
                                       quaternion.value("w").toDouble() * quaternion.value("w").toDouble();
            if (normSquared < 1e-12)
                error(kNodes, path + "/quaternion", QStringLiteral("四元数不能为零范数"));
            else if (std::abs(std::sqrt(normSquared) - 1.0) > 1e-3)
                warning(kNodes, path + "/quaternion", QStringLiteral("四元数不是单位四元数"));
        }
        if (!isInteger(node.value("floor"))) error(kNodes, path + "/floor", QStringLiteral("必须是整数"));
    }

    const QJsonValue edgesValue = bundle.roots.value(kEdges).value("edges");
    if (!edgesValue.isArray()) error(kEdges, "/edges", QStringLiteral("必须是数组"));
    const QJsonArray edges = edgesValue.toArray();
    QSet<QString> edgeIds;
    const QSet<QString>& edgeTypes = supportedJsonEdgeTypes();
    QMap<QString, QVector<QPair<int, QJsonObject>>> routes;
    for (int i = 0; i < edges.size(); ++i) {
        const QString path = QStringLiteral("/edges/%1").arg(i);
        const QJsonObject edge = edges.at(i).toObject();
        const QString id = idString(edge.value("id"));
        if (id.isEmpty()) error(kEdges, path + "/id", QStringLiteral("必须是整数或非空字符串"));
        else if (edgeIds.contains(id)) error(kEdges, path + "/id", QStringLiteral("边 ID 重复"));
        else edgeIds.insert(id);
        const QString from = edge.value("from").toString();
        const QString to = edge.value("to").toString();
        if (!nodeIds.contains(from)) error(kEdges, path + "/from", QStringLiteral("引用的节点不存在"));
        if (!nodeIds.contains(to)) error(kEdges, path + "/to", QStringLiteral("引用的节点不存在"));
        if (from == to && !from.isEmpty()) error(kEdges, path, QStringLiteral("起点和终点不能相同"));
        if (!edge.value("maxSpeed").isDouble() || edge.value("maxSpeed").toDouble() < 0.0)
            error(kEdges, path + "/maxSpeed", QStringLiteral("必须是非负数字"));
        const QString direction = edge.value("direction").toString();
        if (direction != "ONE" && direction != "BOTH")
            error(kEdges, path + "/direction", QStringLiteral("只能是 ONE 或 BOTH"));
        const QJsonArray types = edge.value("type").toArray();
        if (types.isEmpty()) error(kEdges, path + "/type", QStringLiteral("至少需要一种路径类型"));
        QSet<QString> seenTypes;
        for (const QJsonValue& type : types) {
            if (!type.isString() || !edgeTypes.contains(type.toString()))
                error(kEdges, path + "/type", QStringLiteral("包含未知路径类型"));
            else if (seenTypes.contains(type.toString()))
                error(kEdges, path + "/type", QStringLiteral("路径类型不能重复"));
            else seenTypes.insert(type.toString());
        }
        if (!edge.contains("avoidance") || !edge.value("avoidance").isObject()) {
            error(kEdges, path + "/avoidance", QStringLiteral("必须包含完整 avoidance 对象"));
        } else {
            const QJsonObject avoidance = edge.value("avoidance").toObject();
            if (!avoidance.value("enabled").isBool())
                error(kEdges, path + "/avoidance/enabled", QStringLiteral("必须是布尔值"));
            for (const QString& field : {QStringLiteral("left"), QStringLiteral("right"),
                                         QStringLiteral("front"), QStringLiteral("rear")}) {
                if (!avoidance.value(field).isDouble() || avoidance.value(field).toDouble() < 0.0)
                    error(kEdges, path + "/avoidance/" + field, QStringLiteral("必须是非负数字"));
            }
        }
        if (!edge.contains("rotationAllowed") || !edge.value("rotationAllowed").isBool())
            error(kEdges, path + "/rotationAllowed", QStringLiteral("必须包含布尔 rotationAllowed"));
        for (const QString& field : {QStringLiteral("maxAcceleration"),
                                     QStringLiteral("maxDeceleration"), QStringLiteral("maxLoad")}) {
            if (edge.contains(field) &&
                (!edge.value(field).isDouble() || edge.value(field).toDouble() < 0.0))
                error(kEdges, path + QLatin1Char('/') + field, QStringLiteral("必须是非负数字"));
        }
        if (edge.contains("allowedVehicles") && !isStringArray(edge.value("allowedVehicles")))
            error(kEdges, path + "/allowedVehicles", QStringLiteral("必须是字符串数组"));
        if (edge.contains("perception")) {
            const QJsonObject perception = edge.value("perception").toObject();
            if (!edge.value("perception").isObject() || !perception.value("name").isString())
                error(kEdges, path + "/perception/name", QStringLiteral("必须是字符串"));
            if (!isStringArray(perception.value("disabledSensors")))
                error(kEdges, path + "/perception/disabledSensors", QStringLiteral("必须是字符串数组"));
        }
        if (edge.contains("curve")) {
            const QJsonObject curve = edge.value("curve").toObject();
            const QJsonArray points = curve.value("points").toArray();
            if (points.size() != 2)
                error(kEdges, path + "/curve/points", QStringLiteral("必须包含两个内部控制点"));
            for (int pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
                if (!points.at(pointIndex).isObject() ||
                    !hasNumberMembers(points.at(pointIndex).toObject(), {"x", "y", "z"}))
                    error(kEdges, path + QStringLiteral("/curve/points/%1").arg(pointIndex),
                          QStringLiteral("必须包含数字 x/y/z"));
            }
            if (!curve.value("sampleDistance").isDouble() || curve.value("sampleDistance").toDouble() <= 0)
                error(kEdges, path + "/curve/sampleDistance", QStringLiteral("必须是大于 0 的数字"));
        }
        if (!from.isEmpty() && !to.isEmpty() && from != to) {
            const QString route = from < to ? from + QLatin1Char('\n') + to
                                             : to + QLatin1Char('\n') + from;
            routes[route].push_back(qMakePair(i, edge));
        }
    }

    for (auto it = routes.cbegin(); it != routes.cend(); ++it) {
        const QVector<QPair<int, QJsonObject>>& routeEdges = it.value();
        int bothCount = 0;
        QSet<QString> oneDirections;
        for (const QPair<int, QJsonObject>& entry : routeEdges) {
            const QJsonObject& edge = entry.second;
            const QString direction = edge.value("direction").toString();
            if (direction == QStringLiteral("BOTH")) {
                ++bothCount;
            } else if (direction == QStringLiteral("ONE")) {
                const QString directed = edge.value("from").toString() + QLatin1Char('\n') +
                                         edge.value("to").toString();
                if (oneDirections.contains(directed)) {
                    error(kEdges, QStringLiteral("/edges/%1").arg(entry.first),
                          QStringLiteral("同一方向只能存在一条单向路径"));
                }
                oneDirections.insert(directed);
            }
        }
        if (bothCount > 0 && routeEdges.size() != 1) {
            for (const QPair<int, QJsonObject>& entry : routeEdges) {
                error(kEdges, QStringLiteral("/edges/%1").arg(entry.first),
                      QStringLiteral("双向路径不能与同端点的其他路径并存"));
            }
        }
    }

    const QSet<QString> actionTypes = {"lift", "lower", "free_rotate", "rotate_left",
                                       "rotate_right", "stop", "wait", "arrivalOffset"};
    const QSet<QString> bindingTypes = {"ACTION", "PRE_POINT", "CHARGE", "STOP",
                                        "DETECT", "CONNECT", "WAIT", "STOCK"};
    const QJsonValue bindingsValue = bundle.roots.value(kBindings).value("bindings");
    if (!bindingsValue.isArray()) error(kBindings, "/bindings", QStringLiteral("必须是数组"));
    const QJsonArray bindings = bindingsValue.toArray();
    // 旧引用（未标注 bindingType）仍按该点最大动作数校验；
    // 标注了类型的引用按 (pointId, type) 的动作数校验。
    QMap<QString, int> actionCounts;
    QMap<QString, QMap<QString, int>> actionCountsByType;
    for (const QJsonValue& value : bindings) {
        const QJsonObject binding = value.toObject();
        const QString pointId = binding.value("pointId").toString();
        const QString type = binding.value("type").toString();
        for (const QJsonValue& ruleValue : binding.value("actionRules").toArray()) {
            const QJsonObject rule = ruleValue.toObject();
            const int count = rule.value("actions").toArray().size();
            actionCounts[pointId] = std::max(actionCounts.value(pointId), count);
            actionCountsByType[pointId][type] =
                std::max(actionCountsByType.value(pointId).value(type), count);
        }
    }
    for (int i = 0; i < bindings.size(); ++i) {
        const QString path = QStringLiteral("/bindings/%1").arg(i);
        const QJsonObject binding = bindings.at(i).toObject();
        if (!nodeIds.contains(binding.value("pointId").toString()))
            error(kBindings, path + "/pointId", QStringLiteral("引用的节点不存在"));
        const QString type = binding.value("type").toString();
        if (!bindingTypes.contains(type)) error(kBindings, path + "/type", QStringLiteral("未知绑定类型"));
        if (binding.contains("pointName") && !binding.value("pointName").isString())
            error(kBindings, path + "/pointName", QStringLiteral("必须是字符串"));
        if (binding.contains("actions"))
            error(kBindings, path + "/actions", QStringLiteral("不允许使用顶层旧 actions"));
        auto validateActions = [&](const QJsonArray& actions, const QString& actionPath) {
            if (actions.isEmpty()) error(kBindings, actionPath, QStringLiteral("至少需要一个动作"));
            for (int j = 0; j < actions.size(); ++j) {
                const QJsonObject action = actions.at(j).toObject();
                if (!actionTypes.contains(action.value("type").toString()))
                    error(kBindings, actionPath + QStringLiteral("/%1/type").arg(j), QStringLiteral("未知动作类型"));
                const QString actionType = action.value("type").toString();
                if (action.contains("params") && !action.value("params").isDouble())
                    error(kBindings, actionPath + QStringLiteral("/%1/params").arg(j), QStringLiteral("必须是数字"));
                if (actionType == QStringLiteral("arrivalOffset")) {
                    if (!action.value("params").isDouble())
                        error(kBindings, actionPath + QStringLiteral("/%1/params").arg(j), QStringLiteral("arrivalOffset 必须提供数字参数"));
                }
            }
        };
        if (type == QStringLiteral("ACTION") || type == QStringLiteral("PRE_POINT")) {
            if (binding.contains("actions"))
                error(kBindings, path + "/actions", QStringLiteral("已淘汰，必须改用 actionRules"));
            if (!binding.value("actionRules").isArray() ||
                binding.value("actionRules").toArray().isEmpty()) {
                error(kBindings, path + "/actionRules", QStringLiteral("必须是非空数组"));
            } else {
                const QJsonArray rules = binding.value("actionRules").toArray();
                const QString pointId = binding.value("pointId").toString();
                auto validateDirectionNode = [&](const QString& nodeId, const QString& field,
                                                 bool predecessor,
                                                 const QString& rulePath) {
                    if (nodeId.isEmpty()) return;
                    if (!nodeIds.contains(nodeId)) {
                        error(kBindings, rulePath + QLatin1Char('/') + field,
                              QStringLiteral("引用的节点不存在"));
                        return;
                    }
                    bool adjacent = false;
                    for (const QJsonValue& edgeValue : edges) {
                        const QJsonObject edge = edgeValue.toObject();
                        const QString from = edge.value("from").toString();
                        const QString to = edge.value("to").toString();
                        const QString edgeDirection = edge.value("direction").toString();
                        const bool matchesOneWay = predecessor
                            ? (from == nodeId && to == pointId)
                            : (from == pointId && to == nodeId);
                        const bool matchesBidirectional = edgeDirection == QStringLiteral("BOTH") &&
                            ((from == nodeId && to == pointId) ||
                             (from == pointId && to == nodeId));
                        if (matchesOneWay || matchesBidirectional) {
                            adjacent = true;
                            break;
                        }
                    }
                    if (!adjacent)
                        error(kBindings, rulePath + QLatin1Char('/') + field,
                              QStringLiteral("必须引用与当前点直接相连的节点"));
                };
                for (int j = 0; j < rules.size(); ++j) {
                    const QString rulePath = path + QStringLiteral("/actionRules/%1").arg(j);
                    const QJsonObject rule = rules.at(j).toObject();
                    if (!rule.value("actions").isArray()) {
                        error(kBindings, rulePath + "/actions", QStringLiteral("必须是数组"));
                    } else {
                        validateActions(rule.value("actions").toArray(), rulePath + "/actions");
                    }
                    const QString source = rule.value("fromNodeId").toString();
                    const QString target = rule.value("toNodeId").toString();
                    for (const QString& field : {QStringLiteral("fromNodeId"),
                                                 QStringLiteral("toNodeId")}) {
                        if (!rule.contains(field)) continue;
                        const QJsonValue value = rule.value(field);
                        if (!value.isString() || value.toString().isEmpty()) {
                            error(kBindings, rulePath + QLatin1Char('/') + field,
                                  QStringLiteral("必须是非空字符串"));
                        }
                    }
                    // 停用：规则选择交由使用配置的软件处理，因此允许方向字段均未设置。
                    // if (rules.size() > 1 && source.isEmpty() && target.isEmpty())
                    //     error(kBindings, rulePath,
                    //           QStringLiteral("多规则时每条规则至少需要指定直接前驱或直接后继节点"));

                    validateDirectionNode(source, QStringLiteral("fromNodeId"), true, rulePath);
                    validateDirectionNode(target, QStringLiteral("toNodeId"), false, rulePath);
                }
            }
            if (type == QStringLiteral("PRE_POINT") &&
                (!isStringArray(binding.value("boundCarports")) ||
                 binding.value("boundCarports").toArray().isEmpty()))
                error(kBindings, path + "/boundCarports", QStringLiteral("必须是非空字符串数组"));
        }
        if (type == "DETECT" || type == "CONNECT") {
            if (!binding.value("modules").isArray())
                error(kBindings, path + "/modules", QStringLiteral("必须是数组"));
            const QJsonArray modules = binding.value("modules").toArray();
            if (type == QStringLiteral("CONNECT") && modules.isEmpty())
                error(kBindings, path + "/modules", QStringLiteral("CONNECT 至少需要一个模块"));
            const QSet<QString> moduleTypes = {QStringLiteral("elevator"), QStringLiteral("door"),
                                               QStringLiteral("lift"), QStringLiteral("conveyor"),
                                               QStringLiteral("sensor"), QStringLiteral("camera"),
                                               QStringLiteral("custom")};
            for (int j = 0; j < modules.size(); ++j) {
                const QJsonObject module = modules.at(j).toObject();
                const QString modulePath = path + QStringLiteral("/modules/%1").arg(j);
                const QString moduleType = module.value("type").toString();
                if (!module.value("code").isString() || module.value("code").toString().trimmed().isEmpty() ||
                    !moduleTypes.contains(moduleType))
                    error(kBindings, modulePath, QStringLiteral("模块必须包含有效的 code/type"));
                if (type == QStringLiteral("DETECT") &&
                    (module.contains("geometry") || module.contains("connectRole") || module.contains("actions"))) {
                    error(kBindings, modulePath, QStringLiteral("DETECT 模块不支持 geometry、connectRole 或 actions"));
                }
                if (type == QStringLiteral("CONNECT") && module.contains("geometry")) {
                    const QJsonObject geometry = module.value("geometry").toObject();
                    const QJsonObject size = geometry.value("size").toObject();
                    const QJsonObject pose = geometry.value("pose").toObject();
                    const QJsonObject position = pose.value("position").toObject();
                    if (geometry.value("shape").toString() != QStringLiteral("box") ||
                        !hasNumberMembers(size, {"x", "y", "z"}) ||
                        size.value("x").toDouble() <= 0.0 || size.value("y").toDouble() <= 0.0 ||
                        size.value("z").toDouble() <= 0.0 || !hasNumberMembers(position, {"x", "y", "z"}) ||
                        !pose.value("yaw").isDouble()) {
                        error(kBindings, modulePath + "/geometry", QStringLiteral("geometry 必须是完整 box 定义"));
                    }
                }
                if (moduleType == QStringLiteral("elevator")) {
                    if (module.contains("connectRole") &&
                        module.value("connectRole").toString() != QStringLiteral("elevator_hall") &&
                        module.value("connectRole").toString() != QStringLiteral("elevator_cabin")) {
                        error(kBindings, modulePath + "/connectRole", QStringLiteral("必须是 elevator_hall 或 elevator_cabin"));
                    }
                } else if (module.contains("connectRole")) {
                    error(kBindings, modulePath + "/connectRole", QStringLiteral("仅 elevator 模块支持 connectRole"));
                }
                if (type != QStringLiteral("CONNECT")) continue;
                const QJsonArray actions = module.value("actions").toArray();
                if (module.contains("actions") && !module.value("actions").isArray())
                    error(kBindings, modulePath + "/actions", QStringLiteral("必须是数组"));
                for (int actionIndex = 0; actionIndex < actions.size(); ++actionIndex) {
                    const QJsonObject action = actions.at(actionIndex).toObject();
                    const QString actionPath = modulePath + QStringLiteral("/actions/%1").arg(actionIndex);
                    const QString from = action.value("fromNodeId").toString();
                    const QString to = action.value("toNodeId").toString();
                    if (from.isEmpty() && to.isEmpty())
                        error(kBindings, actionPath, QStringLiteral("至少需要 fromNodeId 或 toNodeId"));
                    if ((!from.isEmpty() && !nodeIds.contains(from)) || (!to.isEmpty() && !nodeIds.contains(to)))
                        error(kBindings, actionPath, QStringLiteral("方向节点引用不存在"));
                    const QSet<QString> connectActions = {QStringLiteral("open"), QStringLiteral("close"),
                                                          QStringLiteral("call"), QStringLiteral("transfer"),
                                                          QStringLiteral("release"), QStringLiteral("reset")};
                    if (!connectActions.contains(action.value("action").toString()))
                        error(kBindings, actionPath + "/action", QStringLiteral("包含未知设备动作"));
                    const QString waitMode = action.value("waitMode").toString();
                    const QString maintainMode = action.value("maintainMode").toString();
                    if (waitMode != QStringLiteral("none") && waitMode != QStringLiteral("timer") &&
                        waitMode != QStringLiteral("feedback"))
                        error(kBindings, actionPath + "/waitMode", QStringLiteral("必须是 none、timer 或 feedback"));
                    if (!action.value("waitSec").isDouble() || action.value("waitSec").toDouble() < 0.0 ||
                        !action.value("timeoutSec").isDouble() || action.value("timeoutSec").toDouble() < 0.0)
                        error(kBindings, actionPath, QStringLiteral("等待和超时必须是非负数字"));
                    if (maintainMode != QStringLiteral("once") && maintainMode != QStringLiteral("continuous"))
                        error(kBindings, actionPath + "/maintainMode", QStringLiteral("必须是 once 或 continuous"));
                    if (!action.value("maintainPeriodSec").isDouble() ||
                        (maintainMode == QStringLiteral("once") && action.value("maintainPeriodSec").toDouble() != 0.0) ||
                        (maintainMode == QStringLiteral("continuous") && action.value("maintainPeriodSec").toDouble() <= 0.0))
                        error(kBindings, actionPath + "/maintainPeriodSec", QStringLiteral("与 maintainMode 不匹配"));
                    if (action.contains("doorMode") && moduleType != QStringLiteral("elevator"))
                        error(kBindings, actionPath + "/doorMode", QStringLiteral("仅 elevator 模块支持 doorMode"));
                }
            }
            if (type == QStringLiteral("DETECT")) {
                if (!binding.value("enabled").isBool())
                    error(kBindings, path + "/enabled", QStringLiteral("必须是布尔值"));
                if (!isInteger(binding.value("actionType")) || !isInteger(binding.value("actionMode")))
                    error(kBindings, path, QStringLiteral("actionType/actionMode 必须是整数"));
            } else {
                for (const QString& forbidden : {QStringLiteral("enabled"), QStringLiteral("actionType"),
                                                  QStringLiteral("actionMode"), QStringLiteral("actions"),
                                                  QStringLiteral("actionRules")}) {
                    if (binding.contains(forbidden))
                        error(kBindings, path + QLatin1Char('/') + forbidden, QStringLiteral("CONNECT 不支持该顶层字段"));
                }
            }
        }
        if (type == "CHARGE") {
            if (binding.contains("chargerIp") && !binding.value("chargerIp").isString())
                error(kBindings, path + "/chargerIp", QStringLiteral("必须是字符串"));
            if (binding.contains("boundVehicleIps") && !isStringArray(binding.value("boundVehicleIps")))
                error(kBindings, path + "/boundVehicleIps", QStringLiteral("必须是字符串数组"));
            if (binding.contains("boundVehicleNames") &&
                !isStringArray(binding.value("boundVehicleNames")))
                error(kBindings, path + "/boundVehicleNames", QStringLiteral("必须是字符串数组"));
            if (binding.contains("geometry") && !binding.value("geometry").isObject()) {
                error(kBindings, path + "/geometry", QStringLiteral("geometry 必须是对象"));
            } else if (binding.value("geometry").isObject()) {
                const QJsonObject geometry = binding.value("geometry").toObject();
                const QJsonObject size = geometry.value("size").toObject();
                const QJsonObject pose = geometry.value("pose").toObject();
                const QJsonObject position = pose.value("position").toObject();
                if (geometry.value("shape").toString() != QStringLiteral("box") ||
                    !hasNumberMembers(size, {"x", "y", "z"}) ||
                    size.value("x").toDouble() <= 0.0 || size.value("y").toDouble() <= 0.0 ||
                    size.value("z").toDouble() <= 0.0 || !hasNumberMembers(position, {"x", "y", "z"}) ||
                    !pose.value("yaw").isDouble())
                    error(kBindings, path + "/geometry", QStringLiteral("geometry 必须是完整 box 定义"));
            }
        }
        if (type == "STOP") {
            if (binding.contains("boundVehicleIps") && !isStringArray(binding.value("boundVehicleIps")))
                error(kBindings, path + "/boundVehicleIps", QStringLiteral("必须是字符串数组"));
            if (binding.contains("boundVehicleNames") &&
                !isStringArray(binding.value("boundVehicleNames")))
                error(kBindings, path + "/boundVehicleNames", QStringLiteral("必须是字符串数组"));
        }
        if (type == "WAIT" && !isInteger(binding.value("walkRequest"))) {
            error(kBindings, path + "/walkRequest", QStringLiteral("必须是整数"));
        }
        if (type == "STOCK") {
            if (!binding.value("stockProperties").isObject())
                error(kBindings, path + "/stockProperties", QStringLiteral("必须是对象"));
            if (!binding.value("geometry").isObject()) {
                error(kBindings, path + "/geometry", QStringLiteral("STOCK 必须包含完整 geometry"));
            } else {
                const QJsonObject geometry = binding.value("geometry").toObject();
                const QJsonObject size = geometry.value("size").toObject();
                const QJsonObject pose = geometry.value("pose").toObject();
                const QJsonObject position = pose.value("position").toObject();
                if (geometry.value("shape").toString() != QStringLiteral("box") ||
                    !hasNumberMembers(size, {"x", "y", "z"}) ||
                    size.value("x").toDouble() <= 0.0 || size.value("y").toDouble() <= 0.0 ||
                    size.value("z").toDouble() <= 0.0 || !hasNumberMembers(position, {"x", "y", "z"}) ||
                    !pose.value("yaw").isDouble())
                    error(kBindings, path + "/geometry", QStringLiteral("geometry 必须是完整 box 定义"));
            }
            const QJsonObject stock = binding.value("stockProperties").toObject();
            for (const QString& deprecated : {QStringLiteral("length"), QStringLiteral("width"),
                                               QStringLiteral("height"), QStringLiteral("passageWidth")}) {
                if (stock.contains(deprecated))
                    error(kBindings, path + "/stockProperties/" + deprecated,
                          QStringLiteral("已淘汰，请改用 geometry"));
            }
            if (stock.contains("storageHeight") &&
                (!stock.value("storageHeight").isDouble() ||
                 stock.value("storageHeight").toDouble() < 0.0)) {
                error(kBindings, path + "/stockProperties/storageHeight",
                      QStringLiteral("必须是非负数字"));
            }
            if (stock.contains("approachProfile")) {
                const QJsonObject profile = stock.value("approachProfile").toObject();
                if (!hasNumberMembers(profile, {"lateralDistance", "longitudinalDistance",
                                                "diagonalLongitudinalDistance"}) ||
                    profile.value("lateralDistance").toDouble() <= 0.0 ||
                    profile.value("longitudinalDistance").toDouble() < 0.0 ||
                    profile.value("diagonalLongitudinalDistance").toDouble() <= 0.0)
                    error(kBindings, path + "/stockProperties/approachProfile",
                          QStringLiteral("approachProfile 参数无效"));
            }
            const QJsonArray links = binding.value("linkedActions").toArray();
            for (int j = 0; j < links.size(); ++j) {
                const QJsonObject link = links.at(j).toObject();
                const QString linkPointId = link.value("pointId").toString();
                if (!nodeIds.contains(linkPointId))
                    error(kBindings, path + QStringLiteral("/linkedActions/%1/pointId").arg(j),
                          QStringLiteral("引用的节点不存在"));
                const QString linkType = link.value("bindingType").toString();
                if (link.contains("bindingType")) {
                    if (linkType != QStringLiteral("ACTION") &&
                        linkType != QStringLiteral("PRE_POINT")) {
                        error(kBindings, path + QStringLiteral("/linkedActions/%1/bindingType").arg(j),
                              QStringLiteral("必须是 ACTION 或 PRE_POINT"));
                    }
                }
                if (!isInteger(link.value("actionIndex")) || link.value("actionIndex").toInt() < 0) {
                    error(kBindings, path + QStringLiteral("/linkedActions/%1/actionIndex").arg(j),
                          QStringLiteral("必须是非负整数"));
                    continue;
                }
                // 引用了已删除的绑定类型时回退到该点最大动作数，避免删除属性后新增错误。
                const QMap<QString, int> countsByType = actionCountsByType.value(linkPointId);
                const int availableCount = countsByType.contains(linkType)
                    ? countsByType.value(linkType)
                    : actionCounts.value(linkPointId);
                if (link.value("actionIndex").toInt() >= availableCount)
                    error(kBindings, path + QStringLiteral("/linkedActions/%1/actionIndex").arg(j),
                          QStringLiteral("引用的动作序号不存在"));
            }
        }
    }

    const QJsonValue zonesValue = bundle.roots.value(kZones).value("zones");
    if (!zonesValue.isArray()) error(kZones, "/zones", QStringLiteral("必须是数组"));
    const QJsonArray zones = zonesValue.toArray();
    QSet<QString> zoneIds;
    QSet<QString> zoneNames;
    const QSet<QString> zoneTypes = {"STORAGE", "PARKING", "CHARGING", "RESTRICTED",
                                     "SPEED_LIMIT", "NARROW", "ENTRY", "EXIT",
                                     "WORKSPACE", "GENERIC", "KEYPOINT"};
    const QSet<QString> zoneSubTypes = {"ROUTE", "RESTRICTED", "PUBLIC_RESTRICTED",
                                        "WORKSPACE", "DANGER", "ZONE_RESTRICTED",
                                        "ASSOCIATED", "STAGING", "DEADLOCK_AVOID"};
    for (int i = 0; i < zones.size(); ++i) {
        const QString path = QStringLiteral("/zones/%1").arg(i);
        const QJsonObject zone = zones.at(i).toObject();
        const QString zoneId = zone.value("id").toString();
        if (zoneId.isEmpty()) error(kZones, path + "/id", QStringLiteral("必须是非空字符串"));
        else if (zoneIds.contains(zoneId)) error(kZones, path + "/id", QStringLiteral("区域 ID 重复"));
        else zoneIds.insert(zoneId);
        if (!zone.value("name").isString()) {
            error(kZones, path + "/name", QStringLiteral("必须是字符串"));
        } else {
            const QString zoneName = zone.value("name").toString().trimmed();
            if (zoneName.isEmpty()) {
                error(kZones, path + "/name", QStringLiteral("区域名称不能为空"));
            } else if (zoneNames.contains(zoneName)) {
                error(kZones, path + "/name", QStringLiteral("区域名称不能重复"));
            } else {
                zoneNames.insert(zoneName);
            }
        }
        if (!zoneTypes.contains(zone.value("type").toString()))
            error(kZones, path + "/type", QStringLiteral("未知区域类型"));
        QSet<QString> seenSubTypes;
        for (const QJsonValue& subType : zone.value("subTypes").toArray()) {
            if (!subType.isString() || !zoneSubTypes.contains(subType.toString()))
                error(kZones, path + "/subTypes", QStringLiteral("包含未知区域子类型"));
            else if (seenSubTypes.contains(subType.toString()))
                error(kZones, path + "/subTypes", QStringLiteral("区域子类型不能重复"));
            else seenSubTypes.insert(subType.toString());
        }
        const QJsonArray members = zone.value("members").toArray();
        for (int j = 0; j < members.size(); ++j) {
            const QJsonObject member = members.at(j).toObject();
            const QString memberType = member.value("type").toString();
            const QJsonArray memberNodes = member.value("nodes").toArray();
            if (memberType != "node_group" && memberType != "polygon")
                error(kZones, path + QStringLiteral("/members/%1/type").arg(j), QStringLiteral("未知成员类型"));
            if (memberNodes.isEmpty())
                error(kZones, path + QStringLiteral("/members/%1/nodes").arg(j), QStringLiteral("至少需要一个节点"));
            QSet<QString> uniqueMemberNodes;
            for (const QJsonValue& node : memberNodes) {
                if (!nodeIds.contains(node.toString())) {
                    error(kZones, path + QStringLiteral("/members/%1/nodes").arg(j), QStringLiteral("引用的节点不存在"));
                } else {
                    uniqueMemberNodes.insert(node.toString());
                }
            }
            if (memberType == "polygon" && uniqueMemberNodes.size() < 3)
                error(kZones, path + QStringLiteral("/members/%1/nodes").arg(j), QStringLiteral("多边形至少三个节点"));
        }
    }

    const QJsonValue landmarksValue = bundle.roots.value(kLandmarks).value("landmarks");
    if (!landmarksValue.isArray()) error(kLandmarks, "/landmarks", QStringLiteral("必须是数组"));
    const QJsonArray landmarks = landmarksValue.toArray();
    QSet<QString> landmarkIds;
    for (int i = 0; i < landmarks.size(); ++i) {
        const QString path = QStringLiteral("/landmarks/%1").arg(i);
        const QJsonObject landmark = landmarks.at(i).toObject();
        const QString id = landmark.value("id").toString();
        if (id.isEmpty() || landmarkIds.contains(id)) error(kLandmarks, path + "/id", QStringLiteral("地标 ID 为空或重复"));
        else landmarkIds.insert(id);
        if (!landmark.value("name").isString()) error(kLandmarks, path + "/name", QStringLiteral("必须是字符串"));
        if (!landmark.value("type").isString() || landmark.value("type").toString().isEmpty())
            error(kLandmarks, path + "/type", QStringLiteral("必须是非空字符串"));
        if (!nodeIds.contains(landmark.value("nodeId").toString()))
            error(kLandmarks, path + "/nodeId", QStringLiteral("引用的节点不存在"));
        const QString zoneId = landmark.value("zoneId").toString();
        if (!zoneId.isEmpty() && !zoneIds.contains(zoneId))
            error(kLandmarks, path + "/zoneId", QStringLiteral("引用的区域不存在"));
    }

    const QJsonObject expectedSummary{{"nodeCount", nodes.size()}, {"edgeCount", edges.size()},
                                      {"zoneCount", zones.size()}, {"landmarkCount", landmarks.size()}};
    if (meta.value("summary").toObject() != expectedSummary) {
        warning(kMeta, "/summary", QStringLiteral("统计值与当前数组不一致，保存时将自动更新"));
    }

    return diagnostics;
}

void JsonMapWorkspace::validate() {
    diagnostics_ = JsonMapValidator::validate(bundle());
    emit diagnosticsChanged();
}

}  // namespace jsonv2
}  // namespace forklift_nav
