#ifndef FORKLIFT_NAV_DEPLOY_JSON_EDITOR_WIDGET_H
#define FORKLIFT_NAV_DEPLOY_JSON_EDITOR_WIDGET_H

#include <QByteArray>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "forklift_nav_deploy/json/json_batch_node_generator.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/json/json_map_service.h"
#include "forklift_nav_deploy/ui/editor_session_page.h"
#include "forklift_nav_deploy/ui/virtual_path_direction.h"

class QAction;
class QLabel;
class QComboBox;
class QDoubleSpinBox;
class QDialog;
class QFrame;
class QMenu;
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

class JsonEditorWidget : public QWidget, public IEditorSessionPage {
    Q_OBJECT

public:
    explicit JsonEditorWidget(const QString& initialDirectory = QString(), QWidget* parent = nullptr);
    ~JsonEditorWidget() override;

    bool isDirty() const override;
    /**
     * @brief 加载指定目录的 JSON v2 地图（供宿主程序程序化打开）。
     *
     * 与「导入地图」对话框走同一套流程：提交未完成的编辑 → 未保存时询问 →
     * 校验并装载 → 按当前楼层自动居中取景 → 记操作日志 → 发 mapDirectoryChanged。
     */
    bool loadDirectory(const QString& directory, QString* error = nullptr);
    bool saveSession();
    bool saveSessionAs();
    /**
     * @brief 宿主换保存目标：提交在编辑态后写入指定目录（不弹目录选择对话框）。
     *
     * 用于部署工具页「切换本机文件」：把当前地图原样另存到本机目录，
     * 失败只回 error，不弹模态框。
     *
     * @param logOperation false = 不写「另存地图」操作日志。
     *        部署工具页把地图打包成 zip 保存时会先把六个 JSON 写到缓存暂存目录，
     *        那里不希望出现六文件保存的日志噪声（最终由页面写一条「保存地图压缩包」）。
     */
    bool saveSessionToDirectory(const QString& directory, QString* error = nullptr,
                                bool logOperation = true);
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
    /**
     * @brief 宿主提供车体上的感知配置模板（runtime.yaml 内容）。
     *
     * 解析 `business.route_profile_selection.profiles[].profile_id`，成功后感知配置下拉
     * 使用这里的候选，不再读本机文件；空内容/非法 YAML 时仍进入宿主覆盖态、候选
     * `default` 并返回 false（fail-closed，不回退本机文件）。清除覆盖请调用
     * `clearPerceptionProfileSource()`。
     */
    bool setPerceptionProfileYaml(const QByteArray& yaml, QString* error = nullptr,
                                  bool keepCurrentOnError = false);
    /** @brief 清除宿主覆盖，回到本机 `perceptionProfileLocalPath()` 的文件。 */
    void clearPerceptionProfileSource();
    /**
     * @brief 本机感知配置模板路径（未连接车体/独立工具时使用）。
     *
     * 空 = 内置默认 `<HOME>/work/workspace/config/perception/runtime.yaml`；
     * 支持 `~`/`~/...`、绝对路径、相对运行用户 HOME 的路径。
     */
    void setPerceptionProfileLocalPath(const QString& path);
    /** @brief 当前生效的本机模板绝对路径。 */
    QString perceptionProfileLocalPath() const;
    /** @brief 当前生效的感知配置候选（宿主覆盖优先，否则读本机文件）。 */
    QStringList perceptionProfileIds() const;
    /** @brief 当前是否处于宿主覆盖态（连接车体时；即使读取失败也为 true）。 */
    bool perceptionProfileOverrideActive() const;
    QString currentDirectory() const;
    /**
     * @brief 按当前楼层站点包围盒居中并适应画布。
     *
     * 打开地图、切换楼层后自动调用；宿主也可在画布首次布局完成后再调用一次。
     * 没有任何站点时保持当前视角不动。
     */
    void fitCanvasToCurrentFloor();
    /**
     * @brief 重新读取画布图元样式（站点名颜色/尺寸）并重发底图 Marker。
     *
     * 供宿主设置窗口保存后立即生效：先 `jsonv2::reloadMarkerStyle()` 重读参数，
     * 再让当前 floor 的地图 Marker 重新生成。不会改地图内容、不写文件。
     */
    void reloadCanvasMarkerStyle();
    std::optional<RenderSnapshot> savedSnapshot() const override;

    // ==================== 宿主属性栏接口（ant_ui「站点」页） ====================
    /**
     * @brief 当前选中的站点 ID（保持选择顺序）。
     *
     * 属性页用它判断单/多选与清空；与画布点击、框选、Ctrl 多选保持同步。
     */
    QStringList selectedNodeIds() const;
    /** @brief 站点在 nodes.json 中的编码记录；站点不存在时返回空对象。 */
    QJsonObject nodeRecord(const QString& nodeId) const;
    /** @brief 当前是否已加载可编辑地图。 */
    bool isDocumentWritable() const;
    /**
     * @brief 站点已配置的属性（bindings）列表，供属性页重建「修改/删除属性」菜单。
     *
     * label 与右键菜单完全一致（类型名 + 全局 binding 序号）。
     */
    struct StationAttributeInfo {
        int bindingIndex = -1;
        QString type;
        QString label;
    };
    QVector<StationAttributeInfo> stationAttributes(const QString& nodeId) const;
    /** @brief 「添加属性」菜单项文案（动作属性... 等），与右键菜单共用同一份映射。 */
    static QString stationAttributeActionText(const QString& type);

    /**
     * @brief 保存站点记录：与「修改站点」对话框同一条写入路径。
     *
     * 走 `JsonMapService::replaceRecord("nodes.json", ...)`，含 schema_v2 校验、
     * 撤销栈、属性引用同步（binding.pointName）与工作区刷新。
     */
    bool applyStationRecord(const QString& nodeId, const QJsonObject& record,
                            QString* errorMessage = nullptr);
    /**
     * @brief 用当前选区重建「关联区域」菜单（与画布右键菜单完全一致）。
     *
     * 属性页把它挂在「关联区域」按钮上，菜单显示前调用；内部会先清空再重建。
     */
    void populateStationRegionMenu(QMenu* menu);
    /** @brief 打开现有「添加 <属性>」对话框。 */
    void showAddStationAttributeDialog(const QString& nodeId, const QString& type);
    /** @brief 打开现有「修改 <属性>」对话框；索引/类型已失效时提示并返回。 */
    void showModifyStationAttributeDialog(const QString& nodeId, int bindingIndex,
                                          const QString& type);
    /**
     * @brief 删除一条属性（不弹确认框，由调用方确认）。
     *
     * 删除前校验 bindingIndex 仍指向 expectedNodeId + expectedType，避免菜单
     * 打开期间文档变化时删错记录。
     */
    bool removeStationAttribute(int bindingIndex, const QString& expectedNodeId,
                                const QString& expectedType,
                                QString* errorMessage = nullptr);
    /** @brief 删除当前选中的站点（沿用右键菜单的确认与日志）。 */
    void deleteSelectedStations();
    /**
     * @brief 弹出与画布右键完全一致的站点操作菜单（含属性操作/关联区域/路径操作）。
     *
     * 用于属性页的「更多操作...」；菜单以当前选区为目标，不再按坐标重新命中站点。
     */
    void showStationOperationsMenu(const QPoint& globalPos);

    // ---- 属性页扁平「功能按钮」入口（不再经过「更多操作」菜单） ----
    /** @brief 打开当前单选站点的「修改站点属性」对话框。 */
    void showSelectedStationProperties();
    /** @brief 当前选区关联路径数量，供属性页按钮启用判断。 */
    int selectedAssociatedPathCount() const;
    /** @brief 删除当前选区站点的全部关联路径（带确认）。 */
    void deleteSelectedStationPaths();
    /** @brief 修改关联路径：单选用路径菜单，多选用批量路径对话框。 */
    void showModifyStationPathsMenu(const QPoint& globalPos);
    /** @brief 多选站点统一修改楼层。 */
    void modifySelectedStationFloor();
    /** @brief 用当前多选创建直线/曲线路径。 */
    void createPathFromSelection(bool curve);
    /** @brief 当前单选站点是否存在库位属性。 */
    bool selectedStationHasStockBinding() const;
    /** @brief 按库位 yaw 调整当前单选进库前点（属性页按钮入口）。 */
    void alignSelectedPrePointFromPanel();
    /** @brief 把键盘焦点还给画布（属性页保存/取消后调用，避免抢走编辑快捷键）。 */
    void focusCanvas();

    // ==================== 宿主属性栏接口（ant_ui「路线」页） ====================
    /**
     * @brief 一条路线的只读摘要，供路线页列表与详情使用。
     *
     * key 是 edgeIdKey() 的稳定键（删除/拆分路径导致行号变化后仍可定位）；
     * 楼层来自端点节点，端点缺失时 endpointsValid=false、floor 为 0。
     */
    struct RouteInfo {
        QString key;
        QString idText;
        QString from;
        QString to;
        QString name;
        QStringList types;
        QString direction;
        double maxSpeed = 0.0;
        bool curve = false;
        int fromFloor = 0;
        int toFloor = 0;
        bool endpointsValid = false;
        double length = 0.0;
    };
    /** @brief 当前地图的全部路线（按文档顺序），供路线页筛选与展示。 */
    QVector<RouteInfo> routeInfos() const;
    /** @brief 路线在 edges.json 中的编码记录；路线不存在时返回空对象。 */
    QJsonObject routeRecord(const QString& routeKey) const;
    /** @brief 打开当前单条路线的属性对话框（复用工具边属性编辑链路）。 */
    void showRouteProperties(const QString& routeKey);
    /**
     * @brief 打开曲线编辑面板并定位到指定路线。
     *
     * 端点缺失、端点跨楼层或地图不可编辑时返回 false 并通过 statusMessage
     * 给出原因；成功打开（或同一路线已打开）返回 true。
     */
    bool editRouteCurve(const QString& routeKey);
    /**
     * @brief 删除指定路线（不弹确认框，由调用方确认）。
     *
     * 与现有右键菜单删除路径走同一条 JsonMapService::deleteEdges() 链路，
     * 并复位曲线编辑/Marker 高亮状态。
     */
    bool deleteRoute(const QString& routeKey, QString* errorMessage = nullptr);
    /**
     * @brief 构建「添加站点」菜单并挂到 EditorLayoutManager 的 action 上。
     *
     * 嵌入页（以及独立工具）的「添加站点」按钮都按 Qt 的标准做法弹菜单：
     * action 带 menu → 侧栏 QToolButton 自动 InstantPopup，菜单由 Qt 定位/关闭。
     * 不再在按钮点击栈里 QMenu::exec()，避免嵌套事件循环把主窗口卡住。
     */
    void installAddNodeMenu();

    // ==================== 宿主顶栏/侧栏入口（搜索与标尺测距） ====================
    /**
     * @brief 打开「搜索站点」对话框（宿主顶栏「搜索」按钮入口）。
     *
     * 与工具内 Ctrl+F 等价，只列**当前楼层**站点：楼层下拉框是“当前编辑层”的
     * 唯一权威，跨层列出同 ID/同名站点会让用户定位到画布上看不见的图元。
     * 未打开地图时不弹空对话框，改为发 statusMessage 提示。
     */
    void openSearchDialog();

    /**
     * @brief 进入标尺测距态（宿主「标尺测距」按钮按下）。
     *
     * 与 Ctrl+Q 同一实现；未打开地图时只发提示，重复调用是空操作。
     */
    void startMeasure();
    /** @brief 结束标尺测距态并清除测距线（按钮抬起、切组、页面隐藏时调用）。 */
    void finishMeasure();
    /** @brief 当前是否处于测距态（宿主据此同步按钮勾选，不自行维护状态）。 */
    bool isMeasuring() const;

    /**
     * @brief 在车体当前位姿处添加一个站点（供宿主「快速添加站点」P 键调用）。
     *
     * 与「基于车辆位姿添加站点」菜单不同：未打开地图或未收到 `/current_pose`
     * 时不弹窗询问，直接返回 false 并写 error，便于宿主用状态栏提示。
     */
    bool addStationAtVehiclePose(QString* error = nullptr);

    // ==================== 宿主「区域站点」列表与高亮（需求 12） ====================
    /**
     * @brief 区域站点列表项：一个区域里的一个会员站点。
     *
     * 同一站点可以属于多个区域，因此列表按「区域 + 站点」成行；画布高亮时再按
     * nodeId 去重。区域本身没有 floor 字段，楼层按会员节点的 floor 反查。
     */
    struct ZoneStation {
        QString zoneId;
        QString zoneName;
        QString zoneType;
        QStringList subTypes;
        QString nodeId;
        QString nodeName;
        int floor = 1;
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
    };
    /** @brief 区域站点的精简位置（宿主高亮层只需要 id 与坐标）。 */
    struct ZoneHighlightStation {
        QString id;
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
    };
    /**
     * @brief 取指定楼层上的区域站点明细（按区域顺序、区域成员顺序；同区域内去重）。
     *
     * 同时收 `members[].type == "node_group"` 与 `"polygon"` 的成员节点；区域名称/
     * 类型/子类型和站点名称/坐标一并返回，供区域站点窗口展示、搜索与筛选使用。
     */
    QVector<ZoneStation> zoneStationRows(int floor) const;
    /**
     * @brief 取指定楼层上属于区域（node_group 或 polygon 成员）的站点及其位置。
     *
     * 区域成员本身不带楼层，按节点 `floor` 反查过滤；同一站点属于多个区域时只返回一次。
     * 宿主用它维护独立的 Highlight 层（不占用工具 Overlay/Preview）。
     */
    QVector<ZoneHighlightStation> zoneHighlightStations(int floor) const;

    // ---- 站点位置对齐（部署工具页「对齐站点」） ----
    /**
     * @brief 解析模式2输入的站点 ID 列表。
     *
     * 支持英文逗号、中文逗号、顿号、英文/中文分号、空格、制表、换行；
     * 去掉空项并按输入顺序去重。
     */
    static QStringList parseStationIdInput(const QString& text);

    /**
     * @brief 按基准站点与方向对齐多个站点（模式2 / 程序化入口）。
     *
     * 参考直线过基准站点；前/后/左/右（含斜向）相对基准站点自身朝向，
     * CustomAngle 使用 customAngleDegrees（地图绝对角，度）。只改 XY，
     * Z、楼层、站点朝向不变；基准站点与所有目标站点必须同楼层。
     * 目标列表可包含基准站点 ID（只作基准、不移动）。至少需要一个实际
     * 位移的站点，否则返回 false 且不改文档。
     *
     * 目标先按「距基准点由近到远，同距离按地图方位角」排序，操作结果与
     * ID、输入顺序、选中顺序无关；基准站点保持位置和朝向不变。
     *
     * 两个开关互斥（默认保持旧行为：只对齐、不重排间隔）：
     * - alignEnabled=true 且 uniformSpacing=false：目标按几何顺序投影到
     *   过基准点、沿所选方向的参考线上（保留各目标沿线距离）。
     * - alignEnabled=false 且 uniformSpacing=true：按几何顺序沿「基准点到
     *   最近目标」的实际方向，把第 i 个目标放到距基准 i*intervalMeters 处
     *   （i 从 1 开始）；方向与 direction/customAngle 无关。目标与基准点
     *   重合时返回 false。
     * - 两者都开启：返回 false，错误为「只允许一次操作」，不修改文档。
     * - 两者都关闭：返回 false，不修改文档。
     *
     * 成功时写入一次撤销记录（命令「对齐 JSON 站点（基准 X）」）。
     *
     * @param referenceNodeId 基准站点 ID。
     * @param stationIds     目标站点 ID 列表（允许重复，内部去重后按几何排序）。
     * @param direction      对齐方向枚举（仅 alignEnabled 使用）。
     * @param customAngleDegrees 仅 CustomAngle + alignEnabled 使用，地图绝对角。
     * @param errorMessage   失败原因（可为空）。
     * @param alignEnabled   是否启用对齐（默认 true）。
     * @param uniformSpacing 是否启用统一间隔（默认 false；与 alignEnabled 互斥）。
     * @param intervalMeters 固定间隔（米，必须为有限正数；仅 uniformSpacing 使用）。
     */
    bool alignStations(const QString& referenceNodeId, const QStringList& stationIds,
                       jsonv2::JsonBatchNodeDirection direction, double customAngleDegrees,
                       QString* errorMessage = nullptr, bool alignEnabled = true,
                       bool uniformSpacing = false, double intervalMeters = 0.0);

    /** @brief 模式2文本入口：解析 stationIdsText 后调用 alignStations()。 */
    bool alignStationsByInput(const QString& referenceNodeId, const QString& stationIdsText,
                              jsonv2::JsonBatchNodeDirection direction,
                              double customAngleDegrees, QString* errorMessage = nullptr,
                              bool alignEnabled = true, bool uniformSpacing = false,
                              double intervalMeters = 0.0);

    /**
     * @brief 打开「站点对齐」对话框（模式1 选择站点 + 模式2 输入站点）。
     *
     * 使用当前画布选区作为模式1的站点集合；选区不足 2 个时仍打开，
     * 用户可切到模式2输入。预览只改内存文档，取消/关闭立即还原；
     * 应用后写入撤销栈。无地图时只发状态提示，不弹窗。
     */
    void openStationAlignDialog();

public slots:
    /** @brief 程序化设置选区（供宿主与测试使用；不存在的 ID 会被过滤）。 */
    void selectNodes(const QStringList& nodeIds);

protected:
    void resizeEvent(QResizeEvent* event) override;

signals:
    void perceptionProfileIdsChanged(const QStringList& ids);
    void exitEditRequested();
    void switchProtocolRequested();
    void mapDirectoryChanged(const QString& directory);
    /** @brief 画布选区变化（单选、多选、清空都会发）。 */
    void selectionChanged(const QStringList& nodeIds);
    /**
     * @brief 一次“选中站点”的动作结束，且当前选区非空。
     *
     * 与 selectionChanged 的区别：重复点击同一批站点（选区没变）也会发，
     * 供宿主把右侧页签切回「站点」页；清空选区不发。
     */
    void stationSelectionActivated(const QStringList& nodeIds);
    /** @brief 工作区文档变化（打开地图、编辑、撤销重做、拖拽提交等）。 */
    void documentChanged();
    /**
     * @brief 文档被工具「新建」（Ctrl+N）替换为一张空白新地图。
     *
     * 只在 newDocument() 真正换上空白文档后发一次：编辑、保存、撤销重做都不会发。
     * 宿主据此丢弃“属于上一张图”的会话状态（例如 ant_ui 的文件来源/车体保存目标），
     * 不能再用“当前目录为空”推断换图——新建地图第一次保存前本来就没有目录。
     */
    void documentReplaced();
    /** @brief 需要宿主显示的一条提示（「添加站点」失败原因等，供状态栏使用）。 */
    void statusMessage(const QString& text);
    /**
     * @brief 测距开始/结束（工具内 Ctrl+Q 也会触发）。
     *
     * 宿主用它反向同步「标尺测距」按钮勾选与状态栏提示，不重复实现状态机。
     */
    void measurementStarted();
    void measurementFinished();

private slots:
    void newDocument() override;
    void openDirectory();
    void saveDocument();
    void saveDocumentAs();
    void reloadFromWorkspace();

private:
    void openDocument() override { openDirectory(); }
    void updateFloorCombo();
    void onFloorSelectionChanged(int index);
    QString selectDirectory(const QString& title) const;
    bool confirmReplaceDocument();
    QString nodeAt(const QPointF& world, double tolerance = 0.5) const;
    QJsonObject nodeById(const QString& nodeId) const;
    void setSelectedNodes(const QStringList& nodeIds);
    void addNodeAt(const QPointF& world);
    /** 「添加站点」菜单的三种选择。 */
    enum class AddNodeChoice { VehiclePose, Batch, Manual };
    QMenu* ensureAddNodeMenu();
    void openAddNodeMenuAt(QWidget* anchor);
    void onAddNodeMenuTriggered(QAction* action);
    // 真正的执行入口：菜单触发时用 QTimer 延迟到按钮/菜单事件收尾之后再跑。
    void applyAddNodeChoice(AddNodeChoice choice, bool allowOriginPrompt);
    void showAddNodeMenu(bool enabled);
    // 用 QSignalBlocker 同步「添加站点」按钮/action 的勾选态，绝不触发 toggled 重入。
    void setAddNodeActionChecked(bool checked);
    // 真正的添加逻辑：allowOriginPrompt=false 时缺位姿直接失败，不弹询问框。
    bool addNodeAtVehiclePoseInternal(bool allowOriginPrompt, QString* error);
    void showBatchAddNodeDialog();
    void showVehicleInfo();
    void createEdgeFromSelection(bool curve);
    void showAddEdgeDialog(bool curve);
    void showCurveEditor();
    // 按最终端点解析要编辑的已有边：优先“正在编辑的”边，其次曲线边，最后属性最完整的边。
    int resolveCurveTargetRow(const jsonv2::JsonMapDocument& document, const QString& from,
                              const QString& to, int floor, int preferredRow) const;
    // 把目标边（或新建模板）加载到曲线面板：端点、控制点、采样间距与路径属性。
    // 返回 true 表示当前编辑的是已有边，提交时应原地修改而不是新增。
    bool applyCurveEditorTarget(const QString& fromId, const QString& toId,
                                const QStringList& fitNodeIds);
    void loadCurveEditorControls(bool resetControlPoints);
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
    // 右键菜单入口（画布信号连接）与共用实现；keepSelection=true 时不按坐标重选，
    // 直接以当前选区构建菜单（属性页「更多操作...」用）。
    void showMapContextMenu(const QPointF& world, const QPoint& globalPos);
    void showContextMenu(const QPointF& world, const QPoint& globalPos, bool keepSelection);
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
    /**
     * @brief 新建关联区域对话框。
     *
     * polygonSelection=true（Ctrl 拖框选中 ≥3 个站点）时写入 polygon 成员，
     * 其余情况写入 node_group 成员。
     */
    void showCreateZoneDialog(const QStringList& nodeIds, bool polygonSelection);
    /**
     * @brief 保存前修正空/重复的区域名称。
     *
     * 逐个弹窗要求重新输入，取消返回 false（调用方中止保存）；全部合法后
     * 「修正区域名称」作为单个撤销步骤提交。无需修正时直接返回 true。
     */
    bool ensureUniqueZoneNamesForSave();
    QVector<int> associatedEdgeIndices(const QStringList& nodeIds,
                                       bool requireBothEndpoints) const;
    /** @brief 按 edgeIdKey() 稳定键定位边下标；不存在返回 -1。 */
    int edgeIndexForKey(const QString& routeKey) const;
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
    /** @brief 方向键移动幅度（米）：返回最近一次点「应用/重置数值」后的生效值。 */
    double groupRotateMoveStep() const;
    /** @brief 把整体旋转浮层放到默认位置（画布右上角）；用户拖动过则保持/约束其位置。 */
    void placeGroupRotatePanel();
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
    QStringList orderedCurveNodesForFitting() const;
    void undoJsonCommand();
    void redoJsonCommand();
    void onJsonUndoIndexChanged(int index);

    jsonv2::JsonMapWorkspace workspace_;
    jsonv2::JsonMapService service_;
    /** 本机感知配置模板路径（原始配置；空 = 内置默认）。 */
    QString perceptionProfileLocalPath_;
    /** 宿主（车体）提供的候选；overrideActive 时优先，失败也保持 default。 */
    QStringList perceptionProfileOverrideIds_;
    bool perceptionProfileOverrideActive_ = false;
    QString lastDirectory_;
    // 保存目录对话框已在途：防止快捷键/宿主按钮在对话框弹出前重复进入。
    bool saveDialogOpen_ = false;
    QWidget* canvasRoot_ = nullptr;
    EditorLayoutManager* layoutManager_ = nullptr;
    // 「添加站点」菜单：由 installAddNodeMenu() 建一次，挂到 addStationAction 上；
    // 旧路径（toolStationToggled + QMenu::exec）只在独立工具的画布按钮上保留，
    // 且已改为 popup()（见 showAddNodeMenu）。
    QMenu* addNodeMenu_ = nullptr;
    QAction* addNodeActionVehicle_ = nullptr;
    QAction* addNodeActionBatch_ = nullptr;
    QAction* addNodeActionManual_ = nullptr;
    QMetaObject::Connection toolStationToggleConnection_;
    // 菜单已打开/选项已选中：防止同一动作在嵌套事件里再开一层菜单。
    bool addNodeMenuOpening_ = false;
    bool addNodeActionPending_ = false;
    QFrame* curvePanel_ = nullptr;
    QComboBox* floorCombo_ = nullptr;
    QComboBox* viewCombo_ = nullptr;
    QComboBox* curveFromCombo_ = nullptr;
    QComboBox* curveToCombo_ = nullptr;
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
    QString pointCloudDirectory_;
    bool addNodeMode_ = false;
    bool boxSelecting_ = false;
    QPoint boxStart_;
    QPoint boxCurrent_;
    // 本次选区是否来自 Ctrl 拖框（由 finishBoxSelection 置位，任何 setSelectedNodes 清除）。
    bool selectionFromBox_ = false;
    QStringList selectedNodeIds_;
    // 「避障范围显示」默认关闭，由 EditorProtocolHost 按用户设置下发。
    bool avoidancePreviewEnabled_ = false;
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
    QFrame* groupRotatePanel_ = nullptr;          // 浮层面板（默认停靠画布右上角）
    bool groupRotatePanelUserMoved_ = false;      // 用户拖动过浮层后保持其位置
    QPushButton* groupRotateBtn_ = nullptr;       // "整体旋转"按钮（进入预览态）
    QPushButton* groupRotateApplyBtn_ = nullptr;  // "应用"
    QPushButton* groupRotateCancelBtn_ = nullptr; // "重置位置"
    QDoubleSpinBox* groupRotateAngleEdit_ = nullptr;  // 角度输入（度）
    /** 需求 10/11：方向键的移动幅度输入（米），默认 0.05，仅本次运行有效。 */
    QDoubleSpinBox* groupRotateMoveStepEdit_ = nullptr;
    QPushButton* groupRotateMoveApplyBtn_ = nullptr;  // 移动幅度「应用」
    QPushButton* groupRotateMoveResetBtn_ = nullptr;  // 移动幅度「重置数值」
    /** 点「应用/重置数值」后才生效的移动幅度；方向键读取该值。 */
    double appliedMoveStep_ = 0.05;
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
