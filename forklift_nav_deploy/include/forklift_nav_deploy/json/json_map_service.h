#ifndef FORKLIFT_NAV_DEPLOY_JSON_MAP_SERVICE_H
















































































#define FORKLIFT_NAV_DEPLOY_JSON_MAP_SERVICE_H

#include <QObject>
#include <QMap>
#include <QPointF>
#include <QSet>

#include "forklift_nav_deploy/json/json_map_document.h"

namespace forklift_nav {
namespace jsonv2 {

class JsonMapWorkspace;

enum class EdgeMergeAttributeSource {
    RequireSelection,
    CurrentEdge,
    OppositeEdge
};

enum class EdgeEditStatus {
    Applied,
    MergeRequired,
    Rejected
};

struct EdgeEditResult {
    EdgeEditStatus status = EdgeEditStatus::Rejected;
    int primaryIndex = -1;
    int secondaryIndex = -1;
    JsonEdgeId primaryId = qint64(0);
    std::optional<JsonEdgeId> secondaryId;
    bool topologyChanged = false;
    QString message;
};

struct StockPrePointCandidate {
    QString nodeId;
    QVector<int> edgeIndices;
};

// Batch edits must be explicit: a field that is not mentioned is never copied
// from the currently focused edge to another selected edge.
enum class JsonEdgePatchOperation {
    Keep,
    Set,
    Remove
};

struct JsonEdgePatchField {
    JsonEdgePatchOperation operation = JsonEdgePatchOperation::Keep;
    QJsonValue value;
};

struct JsonEdgePatch {
    QMap<QString, JsonEdgePatchField> fields;

    bool isEmpty() const;
};

// Filled only after a batch patch has passed validation and been committed.
struct JsonEdgePatchResult {
    QVector<JsonEdgeId> updatedEdgeIds;
    QVector<JsonEdgeId> createdEdgeIds;
    int updatedCount = 0;
    int splitCount = 0;
};

// One group of conflicting paths that share the same endpoints.
struct JsonEdgeConflict {
    QString key;               // Stable identity, e.g. "both:N008|N009" or "one:N008|N009".
    QString message;           // Human readable description of the conflict.
    QVector<int> edgeIndices;  // Indices of the offending edges in document().
    bool bidirectional = false;  // True when a BOTH path shares the endpoint pair.
};

class JsonMapService : public QObject {
    Q_OBJECT

public:
    explicit JsonMapService(JsonMapWorkspace* workspace, QObject* parent = nullptr);

    const JsonMapDocument& document() const { return document_; }
    const JsonNode* node(const QString& id) const { return document_.node(id); }
    QString nextNodeId() const;
    JsonEdgeId nextEdgeId() const;
    QString nodeAt(const QPointF& world, int floor, double tolerance = 0.5) const;
    QVector<StockPrePointCandidate> stockPrePointCandidates(
        const QString& stockNodeId) const;
    bool alignPrePointToStockYaw(const QString& stockNodeId, const QString& prePointNodeId,
                                 QString* errorMessage = nullptr);

    bool addNode(int floor, const JsonPoint& position, QString* createdId = nullptr);
    bool addNode(int floor, const JsonPoint& position, const JsonQuaternion& quaternion,
                 QString* createdId = nullptr);
    bool addNodes(int floor, const QVector<JsonPoint>& positions,
                  const QVector<JsonQuaternion>& quaternions,
                  QStringList* createdIds = nullptr);
    bool createEdge(const QString& from, const QString& to, const QString& direction,
                    bool curve, int* createdIndex = nullptr,
                    const QStringList& types = QStringList{QStringLiteral("standard")});
    // Checks whether a separate edge can be added for the requested direction.
    static bool canAppendEdge(const JsonMapDocument& document, const QString& from,
                              const QString& to, const QString& direction);
    QVector<int> curvesToCompleteBidirectionally(const QStringList& nodeIds) const;
    // Already covered segments are accepted without history; count includes completed ONE edges.
    bool createEdgeSequence(const QStringList& nodeIds, const QString& direction,
                            int* createdCount = nullptr);
    bool updateEdges(const QVector<int>& edgeIndices, const QStringList& types,
                     double maxSpeed);
    bool patchEdges(const QVector<int>& edgeIndices, const JsonEdgePatch& patch,
                    const QString& commandText,
                    QString* errorMessage = nullptr,
                    JsonEdgePatchResult* patchResult = nullptr);
    bool deleteEdges(const QVector<int>& edgeIndices);
    // Duplicate endpoint groups that violate the one-path-per-endpoint-pair rule.
    QVector<JsonEdgeConflict> edgeConflicts() const;
    // Human readable summary of edgeConflicts(); empty when the topology is valid.
    QString edgeConflictSummary() const;
    // Single-line summary naming the stations and edge IDs of every conflict group,
    // intended for the log panel. Empty when there is no conflict.
    QString edgeConflictStationSummary(int maxGroups = 5) const;
    bool deleteNodes(const QStringList& nodeIds);
    bool deleteZone(const QString& zoneId);
    bool setNodesFloor(const QStringList& nodeIds, int floor);
    bool addBinding(const QString& nodeId, const QString& type,
                    int* createdIndex = nullptr, QString* errorMessage = nullptr);
    bool addBinding(const QJsonObject& object, int* createdIndex = nullptr,
                    QString* errorMessage = nullptr);
    // 批量写入 Binding：同一站点同一类型覆盖、缺失则新增，单次文档变更（一条撤销记录）
    bool upsertBindings(const QVector<QJsonObject>& objects,
                        const QString& commandText,
                        QString* errorMessage = nullptr);
    // Atomically deploy a paired door/elevator CONNECT configuration.
    bool deployConnect(const QString& nodeId, const QString& moduleType,
                       const QString& code, const QString& pairNodeId = QString(),
                       QString* errorMessage = nullptr);
    bool deleteBindings(const QVector<int>& bindingIndices);
    bool addNodesToZone(const QStringList& nodeIds, const QString& zoneId);
    bool removeNodesFromZone(const QStringList& nodeIds, const QString& zoneId);
    bool createZoneWithNodes(const QString& name, const QString& type,
                             const QStringList& nodeIds, QString* createdId = nullptr);
    bool createZoneWithNodes(const QString& name, const QString& type,
                             const QStringList& subTypes, const QStringList& nodeIds,
                             QString* createdId = nullptr);
    bool createZoneWithNodes(const QString& name, const QString& type,
                             const QStringList& subTypes, const QStringList& nodeIds,
                             const QString& memberType, QString* createdId = nullptr);
    bool moveNodes(const QStringList& nodeIds, double dx, double dy, double dz = 0.0);
    bool previewMoveNodes(const QStringList& nodeIds, double dx, double dy, double dz = 0.0);
    bool rotateNodes(const QStringList& nodeIds, double yawRadians);
    bool previewRotateNodes(const QStringList& nodeIds, double yawRadians);
    // 绕组中心整体旋转（位置 + 朝向），XY 平面绕 (centerX, centerY) 旋转，Z 不变。
    // yawRadians 为正 = 逆时针（右手系、Z 轴向上）。
    bool rotateNodesAroundCenter(const QStringList& nodeIds, double centerX,
                                 double centerY, double yawRadians);
    // 预览版本：直接改 document_，不落盘、不进撤销栈
    bool previewRotateNodesAroundCenter(const QStringList& nodeIds, double centerX,
                                        double centerY, double yawRadians);
    bool renameNode(const QString& nodeId, const QString& name);
    bool setCurveControl(int edgeIndex, int controlIndex, const JsonPoint& point,
                         bool preview = false);
    EdgeEditResult replaceEdgeRecord(
        int edgeIndex, const QJsonObject& object, const QString& commandText,
        EdgeMergeAttributeSource mergeSource = EdgeMergeAttributeSource::RequireSelection);
    bool replaceRecord(const QString& fileName, int index, const QJsonObject& object,
                       const QString& commandText, QString* errorMessage = nullptr);
    /**
     * @brief 一次提交多条绑定修改（作为单个撤销步骤）。
     *
     * 每条记录的 pointId/type 必须与原记录一致，否则整次提交失败，避免索引错位写到别的绑定。
     */
    bool replaceBindings(const QVector<int>& indices, const QVector<QJsonObject>& objects,
                         const QString& commandText, QString* errorMessage = nullptr);

    void applyDocument(const JsonMapDocument& document, const QString& commandText,
                       const QString& mergeKey = QString());
    void commitPreviewNodeTransforms(const QStringList& nodeIds,
                                     const QString& commandText,
                                     const QString& mergeKey = QString());
    void commitPreviewEdge(int edgeIndex, const QString& commandText,
                           const QString& mergeKey = QString());
    bool previewEdge(int edgeIndex, const JsonEdge& edge);
    void previewDocument(const JsonMapDocument& document);

signals:
    void documentChanged();
    void previewDocumentChanged();
    void previewNodesChanged(const QStringList& nodeIds);
    void previewEdgeChanged(int edgeIndex);

private:
    bool writable() const;
    void refresh();
    bool moveNodesImpl(const QStringList& nodeIds, double dx, double dy, double dz,
                       bool preview);
    bool rotateNodesImpl(const QStringList& nodeIds, double yawRadians, bool preview);
    bool rotateNodesAroundCenterImpl(const QStringList& nodeIds, double centerX,
                                     double centerY, double yawRadians, bool preview);

    JsonMapWorkspace* workspace_ = nullptr;
    JsonMapDocument document_;
};

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
