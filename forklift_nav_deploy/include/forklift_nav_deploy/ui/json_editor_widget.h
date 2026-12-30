#ifndef FORKLIFT_NAV_DEPLOY_JSON_EDITOR_WIDGET_H
#define FORKLIFT_NAV_DEPLOY_JSON_EDITOR_WIDGET_H

#include <QPointF>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "forklift_nav_deploy/json/json_batch_node_generator.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/json/json_map_service.h"
#include "forklift_nav_deploy/ui/editor_session_page.h"
#include "forklift_nav_deploy/ui/virtual_path_direction.h"
#include "forklift_nav_deploy/ui/zone_station_data.h"

class QLabel;
class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QDialog;
class QFrame;
class QPushButton;
class QResizeEvent;
class QToolButton;
class QTimer;

namespace forklift_nav {

class EditorLayoutManager;
class EditorActionSet;
class EditorPointCloudController;
class EditorSearchDialog;
class JsonMarkerPublisher;
class JsonVehiclePoseProvider;
class RvizEmbedWidget;
class RulerMeasureHandler;
class ZoneStationDialog;

class JsonEditorWidget : public QWidget, public IEditorSessionPage {
    Q_OBJECT

public:
    explicit JsonEditorWidget(const QString& initialDirectory = QString(), QWidget* parent = nullptr);
    ~JsonEditorWidget() override;

    bool isDirty() const override;
    /** 保存入口：内部自行拦截重入（Ctrl+S 在模态提示框打开时仍可能再次触发）。 */
    bool saveSession();
    /** 另存为入口：同样拦截重入，避免与 saveSession 交叉。 */
    bool saveSessionAs();

    // ==================== 站点对齐 ====================
    /** 解析站点 ID 文本（英文/中文逗号、顿号、分号、空白分隔，去空保序去重）。 */
    static QStringList parseStationIdInput(const QString& text);
    /**
     * @brief 把多个站点投影到以基准站点朝向确定的直线上。
     * @param referenceNodeId 基准站点 ID（不移动）
     * @param stationIds 需要对齐的站点 ID
     * @param direction 对齐方向（前/后/左/右/四对角/自定义绝对角）
     * @param customAngleDegrees 自定义地图绝对角（度），仅 CustomAngle 生效
     * @param alignEnabled 是否启用横向投影；关闭后不做投影
     * @param uniformSpacing 是否按固定间隔重排沿线位置
     * @param intervalMeters 固定间隔（米），uniformSpacing 为 true 时生效
     * @param errorMessage 失败原因
     */
    bool alignStations(const QString& referenceNodeId, const QStringList& stationIds,
                       jsonv2::JsonBatchNodeDirection direction,
                       double customAngleDegrees, QString* errorMessage = nullptr,
                       bool alignEnabled = true, bool uniformSpacing = false,
                       double intervalMeters = 0.0);
    /** alignStations 的文本输入版本：站点点位以文本解析。 */
    bool alignStationsByInput(const QString& referenceNodeId, const QString& stationIdsText,
                              jsonv2::JsonBatchNodeDirection direction,
                              double customAngleDegrees, QString* errorMessage = nullptr,
                              bool alignEnabled = true, bool uniformSpacing = false,
                              double intervalMeters = 0.0);
    /** 打开「站点对齐」可拖动弹窗（模式1：画布选区；模式2：手动输入）。 */
    void openStationAlignDialog();
    QVector<ZoneStation> zoneStationRows(int floor) const;
    QVector<ZoneHighlightStation> zoneHighlightStations(int floor) const;

    SaveResult save() override;
    SaveResult saveAs() override;
    void discardChanges() override;
    void activateSession();
    void deactivateSession();
    void activate() override { activateSession(); }
    void deactivate() override { deactivateSession(); }
    void setPointCloudDisplayMode(PointCloudDisplayMode mode,
                                  bool importedDataAvailable) override;
    /** 避障范围虚线预览开关（窗体头部“避障范围显示”）。 */
    void setAvoidancePreviewEnabled(bool enabled);
    bool avoidancePreviewEnabled() const;
    /** 快速添加站点开关（窗体头部“快速添加站点”）。 */
    void setQuickAddStationEnabled(bool enabled);
    bool quickAddStationEnabled() const;
    /** 把键盘焦点交还 RViz 画布，确保画布快捷键立即生效。 */
    void focusCanvas();
    QString currentDirectory() const;
    std::optional<RenderSnapshot> savedSnapshot() const override;

protected:
    void resizeEvent(QResizeEvent* event) override;

signals:
    void exitEditRequested();
    void switchProtocolRequested();
    void mapDirectoryChanged(const QString& directory);

private slots:
    void newDocument() override;
    void openDirectory();
    void saveDocument();
    void saveDocumentAs();
    void reloadFromWorkspace();

private:
    void openDocument() override { openDirectory(); }
    bool saveSessionInternal();    // 不含重入守卫的实现
    bool saveSessionAsInternal();  // 不含重入守卫的实现
    bool ensureUniqueZoneNamesForSave();
    void updateFloorCombo();
    void onFloorSelectionChanged(int index);
    QString selectDirectory(const QString& title) const;
    bool confirmReplaceDocument();
    QString nodeAt(const QPointF& world, double tolerance = 0.5) const;
    QJsonObject nodeById(const QString& nodeId) const;
    void setSelectedNodes(const QStringList& nodeIds);
    void addNodeAt(const QPointF& world);
    void showAddNodeMenu(bool enabled);
    /** 在车体当前位置添加站点；notifyIfUnavailable 为 true 时无位姿只弹提示，不询问原点。 */
    void addNodeAtVehiclePose(bool notifyIfUnavailable = false);
    void showBatchAddNodeDialog();
    void showVehicleInfo();
    void showInitPoseDialog();
    void openZoneStationDialog();
    void reloadZoneStationDialog();
    void applyZoneHighlightSelection(bool enabled, const QStringList& stationIds);
    void refreshZoneHighlight();
    void createEdgeFromSelection(bool curve);
    void showAddEdgeDialog(bool curve);
    void showCurveEditor();
    // 单向边按起终点顺序匹配，双向边可以从任一方向进入编辑。
    int resolveCurveTargetRow(const jsonv2::JsonMapDocument& document, const QString& from,
                              const QString& to, int floor) const;
    void applyCurveEditorTarget(const QString& fromId, const QString& toId,
                                const QStringList& fitNodeIds);
    void loadCurveEditorControls(bool resetControlPoints);
    jsonv2::JsonCurve curveFromEditor(const jsonv2::JsonNode& start,
                                     const jsonv2::JsonNode& end) const;
    // 与 edgeRow 成对的同端点反向 ONE 边：反向边没有曲线，或与正向曲线镜像一致时才算一对，
    // 这样“正反两条独立曲线”不会被一起改掉。
    int pairedReverseEdgeRow(const jsonv2::JsonMapDocument& document, int edgeRow) const;
    void updateCurveEditorPreview(bool resetControlPoints = false);
    void optimizeCurveEditorControls();
    void updateCurveEditorInfo(const jsonv2::JsonPoint& start,
                               const jsonv2::JsonPoint& control1,
                               const jsonv2::JsonPoint& control2,
                               const jsonv2::JsonPoint& end);
    bool commitCurveEditor();
    void cancelCurveEditor();
    void deleteSelectedNodes();
    void moveSelectedNodes(double dx, double dy);
    void showMapContextMenu(const QPointF& world, const QPoint& globalPos);
    bool showRecordPropertyDialog(const QString& fileName, int index,
                                  const QString& title, const QString& commandText);
    bool applyEdgeRecordWithTopology(int edgeIndex, const QJsonObject& object,
                                     const QString& commandText, QString* errorMessage,
                                     jsonv2::EdgeEditResult* editResult = nullptr);
    void resetTopologyEditingState();
    void showNewBindingDialog(const QString& nodeId, const QString& type,
                              const QString& title);
    void showBindingDialog(const QString& nodeId, const QString& type,
                           int bindingIndex, const QString& title,
                           const QStringList& targetNodeIds = QStringList());
    void editConnectActions(QPushButton* trigger, const QStringList& nodeIds,
                            QDialog* parentDialog, const QString& moduleType);
    void showCreateZoneDialog(const QStringList& nodeIds, bool polygonSelection);
    QVector<int> associatedEdgeIndices(const QStringList& nodeIds,
                                       bool requireBothEndpoints) const;
    QString edgeMenuText(int edgeIndex) const;
    void showBatchEdgeEditDialog(const QVector<int>& edgeIndices, const QString& scopeLabel);
    // Logs pre-existing duplicate paths after a successful edit that no longer blocks on them.
    void logHistoricalEdgeConflicts();
    // Lets the user delete duplicate paths right from the validation failure.
    // Returns true when at least one path was deleted.
    bool promptDuplicateEdgeCleanup(QString* remainingMessage = nullptr);
    // Shows duplicate path cleanup for topology rejections, plain warning otherwise.
    void reportEdgeApplyFailure(const QString& title, const QString& error);
    void beginBoxSelection(const QPoint& screen);
    void updateBoxSelection(const QPoint& screen);
    void finishBoxSelection();
    void beginCurveControlDrag(const QPointF& world);
    void updateCurveControlDrag(const QPointF& world);
    void finishCurveControlDrag();
    void resetMapInteraction();
    void configureActions();
    void showSearchDialog();
    void moveSelectedNodes3d(double dx, double dy, double dz);
    void moveSelectedAlongHeading(double forward, double lateral);
    void alignSelectedPrePointToStockYaw();
    void rotateSelectedNodes(double radians);
    void beginNodeTransformPreview(const QString& kind);
    void commitPendingNodeTransform();

    // ==================== 框选整体旋转 ====================
    /** 刷新整体旋转面板：重算选区包围盒中心、更新中心显示与按钮可用性 */
    void refreshGroupRotateUi();
    /** 点击"整体旋转"：记录预览基线并进入旋转预览态 */
    void beginGroupRotate();
    /** 角度变化：基于基线快照重算，避免多次输入角度累积叠加 */
    void applyGroupRotatePreview();
    /** 应用：把当前预览提交进撤销栈 */
    void commitGroupRotate();
    /** 重置/取消：回到旋转前的基线快照 */
    void cancelGroupRotate();
    void cycleVirtualPathDirection();
    bool confirmBidirectionalCurveCompletion(const QStringList& nodeIds, const QString& direction,
                                              QWidget* parent) const;
    void commitVirtualPath();
    void updateVirtualPathPreview();
    /** 按当前选中站点重算避障虚线预览（仅两端都选中的路径） */
    void refreshAvoidancePreview();
    /** 多选站点自动预览所对应的路径下标 */
    QVector<int> avoidancePreviewEdgeIndices() const;
    /** 统一把“路径下标 + 草稿参数”转成稳定 ID 后交给发布器 */
    void applyAvoidancePreview(const QVector<int>& edgeIndices,
                               const QMap<int, jsonv2::JsonAvoidance>& overrides);
    QStringList orderedVirtualNodes() const;
    void undoJsonCommand();
    void redoJsonCommand();
    void onJsonUndoIndexChanged(int index);

    jsonv2::JsonMapWorkspace workspace_;
    jsonv2::JsonMapService service_;
    QString lastDirectory_;
    QWidget* canvasRoot_ = nullptr;
    EditorLayoutManager* layoutManager_ = nullptr;
    QFrame* curvePanel_ = nullptr;
    QComboBox* floorCombo_ = nullptr;
    QComboBox* viewCombo_ = nullptr;
    QComboBox* curveFromCombo_ = nullptr;
    QComboBox* curveToCombo_ = nullptr;
    QComboBox* curveDirectionCombo_ = nullptr;
    QCheckBox* curveSyncReverse_ = nullptr;
    QPushButton* curveConfirmBtn_ = nullptr;
    QDoubleSpinBox* curveCp1X_ = nullptr;
    QDoubleSpinBox* curveCp1Y_ = nullptr;
    QDoubleSpinBox* curveCp2X_ = nullptr;
    QDoubleSpinBox* curveCp2Y_ = nullptr;
    QDoubleSpinBox* curveSampleDistance_ = nullptr;
    QLabel* curveSampleCountLabel_ = nullptr;
    QLabel* curveLengthLabel_ = nullptr;
    RvizEmbedWidget* canvas_ = nullptr;
    JsonMarkerPublisher* markerPublisher_ = nullptr;
    EditorActionSet* actions_ = nullptr;
    RulerMeasureHandler* rulerHandler_ = nullptr;
    EditorPointCloudController* pointCloudController_ = nullptr;
    JsonVehiclePoseProvider* vehiclePoseProvider_ = nullptr;
    EditorSearchDialog* searchDialog_ = nullptr;
    ZoneStationDialog* zoneStationDialog_ = nullptr;
    QTimer* zoneFlashTimer_ = nullptr;
    QStringList zoneHighlightNodeIds_;
    bool zoneFlashPhase_ = true;
    QString pointCloudDirectory_;
    bool addNodeMode_ = false;
    bool boxSelecting_ = false;
    bool selectionFromBox_ = false;
    QPoint boxStart_;
    QPoint boxCurrent_;
    QStringList selectedNodeIds_;
    // 「避障范围显示」默认关闭，由 EditorProtocolHost 按用户设置下发。
    bool avoidancePreviewEnabled_ = false;
    // 「快速添加站点」默认关闭；开启后 A 键在车体当前位置新增站点，不再旋转选中站点。
    bool quickAddStationEnabled_ = false;
    // 保存重入守卫：保存失败/成功会弹出模态提示，Ctrl+S 在提示期间仍可命中快捷键，
    // 重入会重复写盘并叠加多层模态框，因此同一时刻只允许一次保存。
    bool saveInProgress_ = false;
    int activeCurveEdge_ = -1;
    int draggingCurveControl_ = -1;
    bool curveDragChanged_ = false;
    jsonv2::JsonMapDocument curveDragBefore_;
    jsonv2::JsonMapDocument curveEditBase_;
    jsonv2::JsonEdge curveEditTemplate_;
    QStringList curveFitNodeIds_;
    int curveEditRow_ = -1;
    bool curvePanelUpdating_ = false;
    QTimer* transformCommitTimer_ = nullptr;
    bool transformPreviewActive_ = false;
    QString transformPreviewKind_;
    QStringList transformPreviewNodeIds_;

    // ---------- 框选整体旋转 ----------
    QFrame* groupRotatePanel_ = nullptr;          // 浮层面板
    QPushButton* groupRotateBtn_ = nullptr;       // "整体旋转"按钮（进入预览态）
    QPushButton* groupRotateApplyBtn_ = nullptr;  // "应用"
    QPushButton* groupRotateCancelBtn_ = nullptr; // "重置"
    QDoubleSpinBox* groupRotateAngleEdit_ = nullptr;  // 角度输入（度）
    QLabel* groupRotateCenterLabel_ = nullptr;    // 中心坐标显示
    QPointF groupRotateCenter_;                   // 选区包围盒中心（XY）
    bool groupRotateActive_ = false;              // 是否处于旋转预览态
    jsonv2::JsonMapDocument groupRotateBaseDoc_;  // 预览基线快照（防止角度累积）
    QTimer* groupRotatePreviewTimer_ = nullptr;   // 角度输入防抖（80ms）
    double groupRotateLastAngleDeg_ = 0.0;        // 上次已应用的角度（增量应用用）
    VirtualPathDirection virtualDirection_ = kDefaultVirtualPathDirection;
    QStringList virtualNodeOrder_;
    int lastUndoIndex_ = 0;
    int lastUndoCount_ = 0;
    QString pendingHistoryAction_;
};

}  // namespace forklift_nav

#endif
