#include "forklift_nav_deploy/ui/json_editor_widget.h"
#include "forklift_nav_deploy/json/json_batch_node_generator.h"
#include "forklift_nav_deploy/json/json_curve_fit.h"
#include "forklift_nav_deploy/json/json_edge_types.h"
#include "forklift_nav_deploy/json/json_geometry_transform.h"
#include "forklift_nav_deploy/json/json_rviz_marker_builder.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/ui/editor_action_set.h"
#include "forklift_nav_deploy/ui/dialogs/editor_search_dialog.h"
#include "forklift_nav_deploy/ui/dialogs/ndt_init_pose_dialog.h"
#include "forklift_nav_deploy/ui/dialogs/zone_station_dialog.h"
#include "forklift_nav_deploy/ui/editor_point_cloud_controller.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/json_duplicate_edge_dialog.h"
#include "forklift_nav_deploy/ui/json_value_editor.h"
#include "forklift_nav_deploy/ui/reorder_visibility.h"
#include "forklift_nav_deploy/ui/handlers/ruler_measure_handler.h"
#include "forklift_nav_deploy/ui/layout/editor_layout_manager.h"
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"
#include "forklift_nav_deploy/utils/station_align.h"

#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/map_selection_geometry.h"
#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"

#include <ros/ros.h>
#include <geometry_msgs/PoseStamped.h>
#include <visualization_msgs/Marker.h>
#include <visualization_msgs/MarkerArray.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include <QAbstractItemView>
#include <QColor>
#include <QComboBox>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDateTime>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFont>
#include <QFormLayout>
#include <QGuiApplication>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QMutex>
#include <QMutexLocker>
#include <QPlainTextEdit>
#include <QPair>
#include <QPalette>
#include <QPushButton>
#include <QPointer>
#include <QRadioButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScreen>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QUuid>
#include <QVBoxLayout>
#include <QWindow>


namespace forklift_nav {


namespace {

// 框选/操作点位时是否在 RViz 显示选区中心的橙黄色标记（圆盘 + “旋转中心”文字）。
// 默认关闭：操作点位不显示起始位置的橙黄色点。需要恢复显示时改为 true 即可。
constexpr bool kShowGroupRotateCenterMarker = false;

constexpr const char* kCustomProfileAction = "perception-profile-custom-action";

struct PerceptionProfileCatalogResult {
    QStringList profileIds;
    QString sourcePath;
    QString error;
    bool loadedFromConfig = false;
};

class PerceptionProfileCatalog {
public:
    explicit PerceptionProfileCatalog(QString path) : path_(std::move(path)) {}

    PerceptionProfileCatalogResult load() const {
        const QFileInfo fileInfo(path_);
        const bool exists = fileInfo.exists();
        const bool isFile = fileInfo.isFile();
        const qint64 size = isFile ? fileInfo.size() : -1;
        const qint64 modifiedMs = isFile ? fileInfo.lastModified().toMSecsSinceEpoch() : -1;

        QMutexLocker lock(&mutex_);
        if (cacheInitialized_ && cachedExists_ == exists && cachedIsFile_ == isFile &&
            cachedSize_ == size && cachedModifiedMs_ == modifiedMs) {
            return cachedResult_;
        }

        PerceptionProfileCatalogResult result;
        result.sourcePath = path_;
        if (path_.isEmpty()) {
            result.error = QStringLiteral("未找到 forklift_perception_console ROS 包");
        } else if (!isFile) {
            result.error = QStringLiteral("配置文件不存在或不是普通文件");
        } else {
            QFile file(path_);
            if (!file.open(QIODevice::ReadOnly)) {
                result.error = file.errorString();
            } else {
                result = parse(path_, QString::fromUtf8(file.readAll()));
            }
        }

        if (!result.loadedFromConfig) {
            result.profileIds = QStringList() << QStringLiteral("default");
            if (result.sourcePath.isEmpty()) result.sourcePath = path_;
        }
        cachedExists_ = exists;
        cachedIsFile_ = isFile;
        cachedSize_ = size;
        cachedModifiedMs_ = modifiedMs;
        cachedResult_ = result;
        cacheInitialized_ = true;
        return result;
    }

private:
    static void appendProfileId(const YAML::Node& profile, QStringList* ids) {
        if (!profile || !profile.IsMap()) return;
        const YAML::Node idNode = profile["profile_id"];
        if (!idNode || !idNode.IsScalar()) return;
        const QString id = QString::fromStdString(idNode.as<std::string>());
        if (!id.isEmpty() && !ids->contains(id)) ids->append(id);
    }

    static PerceptionProfileCatalogResult parse(const QString& path, const QString& content) {
        PerceptionProfileCatalogResult result;
        result.sourcePath = path;
        try {
            const YAML::Node root = YAML::Load(content.toStdString());
            YAML::Node profiles = root;
            const QStringList profilePath{
                QStringLiteral("business"),
                QStringLiteral("route_profile_selection"),
                QStringLiteral("profiles")};
            for (const QString& key : profilePath) {
                if (!profiles || !profiles.IsMap()) {
                    result.error = QStringLiteral("配置层级无效：%1").arg(key);
                    break;
                }
                profiles = profiles[key.toStdString()];
            }

            if (result.error.isEmpty()) {
                if (!profiles) {
                    result.error =
                        QStringLiteral("配置缺少 business.route_profile_selection.profiles");
                } else if (profiles.IsMap()) {
                    for (const auto& entry : profiles)
                        appendProfileId(entry.second, &result.profileIds);
                } else if (profiles.IsSequence()) {
                    for (const YAML::Node& entry : profiles)
                        appendProfileId(entry, &result.profileIds);
                } else {
                    result.error = QStringLiteral("profiles 必须是 map 或 sequence");
                }
                if (result.error.isEmpty() && result.profileIds.isEmpty())
                    result.error = QStringLiteral("profiles 中没有有效的标量 profile_id");
            }
            result.loadedFromConfig = result.error.isEmpty();
        } catch (const YAML::Exception& exception) {
            result.error = QString::fromStdString(exception.what());
        } catch (const std::exception& exception) {
            result.error = QString::fromStdString(exception.what());
        }

        if (!result.loadedFromConfig)
            result.profileIds = QStringList() << QStringLiteral("default");
        return result;
    }

    QString path_;
    mutable QMutex mutex_;
    mutable bool cacheInitialized_ = false;
    mutable bool cachedExists_ = false;
    mutable bool cachedIsFile_ = false;
    mutable qint64 cachedSize_ = -1;
    mutable qint64 cachedModifiedMs_ = -1;
    mutable PerceptionProfileCatalogResult cachedResult_;
};

PerceptionProfileCatalogResult loadDefaultPerceptionProfileCatalog() {
    static const QString configPath = QDir(QDir::homePath()).absoluteFilePath(
        QStringLiteral("work/workspace/config/perception/runtime.yaml"));
    static PerceptionProfileCatalog catalog(
        configPath);
    return catalog.load();
}

bool isCustomProfileAction(const QComboBox* combo, int index) {
    return combo->itemData(index, Qt::UserRole).toString() ==
           QString::fromLatin1(kCustomProfileAction);
}

int findProfileIndex(const QComboBox* combo, const QString& value) {
    for (int index = 0; index < combo->count(); ++index) {
        if (!isCustomProfileAction(combo, index) && combo->itemText(index) == value)
            return index;
    }
    return -1;
}

void selectOrAddProfileValue(QComboBox* combo, const QString& value) {
    if (value.isEmpty()) {
        combo->setCurrentIndex(-1);
        return;
    }
    int index = findProfileIndex(combo, value);
    if (index < 0) {
        const int actionIndex = combo->count() > 0 && isCustomProfileAction(combo, combo->count() - 1)
            ? combo->count() - 1 : combo->count();
        combo->insertItem(actionIndex, value);
        index = actionIndex;
    }
    combo->setCurrentIndex(index);
}

void addCustomProfileAction(QComboBox* combo, QWidget* parent) {
    const int actionIndex = combo->count();
    combo->addItem(QStringLiteral("自定义…"));
    combo->setItemData(actionIndex, QString::fromLatin1(kCustomProfileAction), Qt::UserRole);
    auto lastSelectedIndex = std::make_shared<int>(combo->currentIndex());
    QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), combo,
                     [combo, lastSelectedIndex](int index) {
        if (!isCustomProfileAction(combo, index)) *lastSelectedIndex = index;
    });
    QObject::connect(combo, QOverload<int>::of(&QComboBox::activated), combo,
                     [combo, parent, lastSelectedIndex](int index) {
        if (!isCustomProfileAction(combo, index)) return;

        bool accepted = false;
        const QString value = QInputDialog::getText(
            parent, QStringLiteral("自定义感知配置"),
            QStringLiteral("请输入 profile_id："), QLineEdit::Normal, QString(),
            &accepted).trimmed();
        if (!accepted || value.isEmpty()) {
            combo->setCurrentIndex(*lastSelectedIndex);
            return;
        }

        selectOrAddProfileValue(combo, value);
        *lastSelectedIndex = combo->currentIndex();
    });
}

class DraggableCurvePanel : public QFrame {
public:
    explicit DraggableCurvePanel(QWidget* parent) : QFrame(parent) {}

    void setDragHandle(QWidget* handle) {
        if (dragHandle_) dragHandle_->removeEventFilter(this);
        dragHandle_ = handle;
        if (dragHandle_) dragHandle_->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched != dragHandle_) return QFrame::eventFilter(watched, event);
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() != Qt::LeftButton) return false;
            dragging_ = true;
            dragOffset_ = mouse->globalPos() - mapToGlobal(QPoint(0, 0));
            return true;
        }
        if (event->type() == QEvent::MouseMove && dragging_) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            const QPoint globalTarget = mouse->globalPos() - dragOffset_;
            QPoint target = globalTarget;
            if (QWidget* owner = parentWidget()) {
                target = owner->mapFromGlobal(globalTarget);
                target.setX(std::max(0, std::min(target.x(), owner->width() - width())));
                target.setY(std::max(0, std::min(target.y(), owner->height() - height())));
            }
            move(target);
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease && dragging_) {
            dragging_ = false;
            return true;
        }
        return false;
    }

private:
    QWidget* dragHandle_ = nullptr;
    bool dragging_ = false;
    QPoint dragOffset_;
};

QPushButton* createChromeButton(const QString& text, QWidget* parent) {
    auto* button = new QPushButton(text, parent);
    button->setObjectName(QStringLiteral("jsonChromeButton"));
    return button;
}

QPoint pathEditDialogPosition(QWidget* source, const QSize& dialogSize) {
    QWidget* const owner = DialogPresenter::ownerFor(source);
    const QRect ownerFrame = owner ? owner->frameGeometry()
                                  : (source ? source->frameGeometry() : QRect());
    const QPoint desired(ownerFrame.right() - dialogSize.width() - 24,
                         ownerFrame.top() + 72);

    QScreen* screen = nullptr;
    for (QScreen* candidate : QGuiApplication::screens()) {
        if (candidate && candidate->geometry().contains(ownerFrame.center())) {
            screen = candidate;
            break;
        }
    }
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return desired;

    const QRect available = screen->availableGeometry();
    const int maximumX = std::max(available.left(),
                                  available.right() - dialogSize.width() + 1);
    const int maximumY = std::max(available.top(),
                                  available.bottom() - dialogSize.height() + 1);
    return QPoint(qBound(available.left(), desired.x(), maximumX),
                  qBound(available.top(), desired.y(), maximumY));
}

void showEdgePatchResultDialog(QWidget* source, int updatedCount, int splitCount,
                               int rangeCount, const QStringList& updatedEdges,
                               const QStringList& createdEdges) {
    QDialog dialog(source);
    dialog.setWindowTitle(QStringLiteral("路径属性已应用"));
    dialog.setModal(true);

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto* summary = new QLabel(&dialog);
    summary->setWordWrap(true);
    if (splitCount > 0) {
        summary->setText(QStringLiteral(
            "已拆分 %1 条双向路径，新增 %2 条单向路径。\n"
            "当前范围共 %3 条路径。\n\n"
            "修改尚未写入磁盘，请保存地图。")
                             .arg(splitCount)
                             .arg(createdEdges.size())
                             .arg(rangeCount));
    } else {
        summary->setText(QStringLiteral(
            "已修改 %1 条路径。\n"
            "当前范围共 %2 条路径。\n\n"
            "修改尚未写入磁盘，请保存地图。")
                             .arg(updatedCount)
                             .arg(rangeCount));
    }
    layout->addWidget(summary);

    auto* detailsButton = new QToolButton(&dialog);
    detailsButton->setText(QStringLiteral("查看路径明细"));
    detailsButton->setCheckable(true);
    detailsButton->setChecked(false);
    detailsButton->setArrowType(Qt::RightArrow);
    detailsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    layout->addWidget(detailsButton, 0, Qt::AlignLeft);

    auto* details = new QWidget(&dialog);
    auto* detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);

    auto* pathList = new QListWidget(details);
    pathList->setSelectionMode(QAbstractItemView::NoSelection);
    pathList->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    pathList->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    pathList->setMinimumHeight(140);
    detailsLayout->addWidget(pathList);

    const auto addSection = [pathList](const QString& title, const QStringList& entries) {
        if (entries.isEmpty()) return;
        auto* header = new QListWidgetItem(title, pathList);
        header->setFlags(header->flags() & ~Qt::ItemIsSelectable);
        QFont headerFont = header->font();
        headerFont.setBold(true);
        header->setFont(headerFont);
        for (const QString& entry : entries) {
            auto* item = new QListWidgetItem(entry, pathList);
            item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
        }
    };
    addSection(QStringLiteral("已修改路径（%1）").arg(updatedEdges.size()), updatedEdges);
    addSection(QStringLiteral("新生成路径（%1）").arg(createdEdges.size()), createdEdges);
    details->setVisible(false);
    layout->addWidget(details, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    layout->addWidget(buttons);

    QObject::connect(detailsButton, &QToolButton::toggled, &dialog,
                     [detailsButton, details, &dialog](bool expanded) {
                         detailsButton->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
                         details->setVisible(expanded);
                         dialog.adjustSize();
                     });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    QScreen* screen = QGuiApplication::primaryScreen();
    if (source && source->windowHandle() && source->windowHandle()->screen()) {
        screen = source->windowHandle()->screen();
    }
    const QRect available = screen ? screen->availableGeometry() : QRect(0, 0, 1024, 768);
    const int maxWidth = std::max(1, available.width() - 40);
    const int maxHeight = std::max(1, available.height() - 40);
    dialog.setMinimumSize(std::min(460, maxWidth), std::min(220, maxHeight));
    dialog.setMaximumSize(std::min(720, maxWidth), std::min(560, maxHeight));
    dialog.resize(std::min(560, maxWidth), std::min(300, maxHeight));
    DialogPresenter::exec(&dialog, source);
}

QJsonObject parseObject(const QString& text, bool* ok) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &error);
    const bool valid = error.error == QJsonParseError::NoError && document.isObject();
    if (ok) *ok = valid;
    return valid ? document.object() : QJsonObject();
}

QString edgeIdKey(const jsonv2::JsonEdgeId& id) {
    return jsonv2::edgeIdKey(id);
}

enum class EdgeSideFilter {
    All = 0,
    Left = 1,
    Right = 2,
};

enum class EdgeSideCategory {
    None = 0,
    Left = 1,
    Right = 2,
    Both = 3,
};

struct EdgeGeometryAnchor {
    bool valid = false;
    double startX = 0.0;
    double startY = 0.0;
    double endX = 0.0;
    double endY = 0.0;
    double midX = 0.0;
    double midY = 0.0;
};

EdgeGeometryAnchor edgeGeometryAnchor(const jsonv2::JsonMapDocument& document,
                                      const jsonv2::JsonEdge& edge) {
    EdgeGeometryAnchor anchor;
    const jsonv2::JsonNode* fromNode = document.node(edge.from);
    const jsonv2::JsonNode* toNode = document.node(edge.to);
    if (!fromNode || !toNode) return anchor;
    anchor.valid = true;
    anchor.startX = fromNode->position.x;
    anchor.startY = fromNode->position.y;
    anchor.endX = toNode->position.x;
    anchor.endY = toNode->position.y;
    if (edge.curve && edge.curve->controlPoints.size() == 2) {
        const jsonv2::JsonPoint& c1 = edge.curve->controlPoints.at(0);
        const jsonv2::JsonPoint& c2 = edge.curve->controlPoints.at(1);
        anchor.midX = (anchor.startX + 3.0 * c1.x + 3.0 * c2.x + anchor.endX) / 8.0;
        anchor.midY = (anchor.startY + 3.0 * c1.y + 3.0 * c2.y + anchor.endY) / 8.0;
    } else {
        anchor.midX = (anchor.startX + anchor.endX) / 2.0;
        anchor.midY = (anchor.startY + anchor.endY) / 2.0;
    }
    return anchor;
}

EdgeSideCategory classifyEdgeSide(const jsonv2::JsonMapDocument& document,
                                  const jsonv2::JsonEdge& edge,
                                  const EdgeGeometryAnchor& reference) {
    if (!reference.valid) return EdgeSideCategory::None;
    if (edge.direction == QStringLiteral("BOTH")) return EdgeSideCategory::Both;
    const double directionX = reference.endX - reference.startX;
    const double directionY = reference.endY - reference.startY;
    const double referenceLength = std::hypot(directionX, directionY);
    if (referenceLength <= 1e-9) return EdgeSideCategory::None;
    const EdgeGeometryAnchor candidate = edgeGeometryAnchor(document, edge);
    if (!candidate.valid) return EdgeSideCategory::None;
    const double candidateX = candidate.endX - candidate.startX;
    const double candidateY = candidate.endY - candidate.startY;
    const double candidateLength = std::hypot(candidateX, candidateY);
    if (candidateLength <= 1e-9) return EdgeSideCategory::None;
    // 以第一条路径方向为基准：同向为右、反向为左（仅用于筛选展示）。
    const double cosine =
        (directionX * candidateX + directionY * candidateY) /
        (referenceLength * candidateLength);
    constexpr double kDirectionTolerance = 1e-4;
    if (cosine > kDirectionTolerance) return EdgeSideCategory::Right;
    if (cosine < -kDirectionTolerance) return EdgeSideCategory::Left;
    return EdgeSideCategory::None;
}

bool edgeMatchesSideFilter(EdgeSideCategory category, EdgeSideFilter filter) {
    if (filter == EdgeSideFilter::All) return true;
    if (filter == EdgeSideFilter::Left) {
        return category == EdgeSideCategory::Left || category == EdgeSideCategory::Both;
    }
    if (filter == EdgeSideFilter::Right) {
        return category == EdgeSideCategory::Right || category == EdgeSideCategory::Both;
    }
    return false;
}

bool edgeReachesNode(const jsonv2::JsonEdge& edge, const QString& nodeId,
                     QString* predecessorId) {
    if (edge.direction == QStringLiteral("ONE") && edge.to == nodeId) {
        if (predecessorId) *predecessorId = edge.from;
        return true;
    }
    if (edge.direction == QStringLiteral("BOTH")) {
        if (edge.to == nodeId) {
            if (predecessorId) *predecessorId = edge.from;
            return true;
        }
        if (edge.from == nodeId) {
            if (predecessorId) *predecessorId = edge.to;
            return true;
        }
    }
    return false;
}

QVector<QVector<jsonv2::JsonPoint>> stockApproachPreviewPaths(
    const jsonv2::JsonMapDocument& document, const QString& stockId,
    double lateralDistance, double longitudinalDistance, double diagonalDistance) {
    const jsonv2::JsonNode* stock = document.node(stockId);
    if (!stock || lateralDistance <= 0.0 || longitudinalDistance < 0.0 ||
        diagonalDistance <= 0.0) return {};

    QVector<QVector<jsonv2::JsonPoint>> paths;
    QSet<QString> seen;
    for (const jsonv2::JsonEdge& stockEdge : document.edges) {
        QString prePointId;
        if (!edgeReachesNode(stockEdge, stockId, &prePointId)) continue;
        const jsonv2::JsonNode* prePoint = document.node(prePointId);
        if (!prePoint || prePoint->floor != stock->floor) continue;

        for (const jsonv2::JsonEdge& entryEdge : document.edges) {
            QString predecessorId;
            if (!edgeReachesNode(entryEdge, prePointId, &predecessorId) ||
                predecessorId == stockId) continue;
            const jsonv2::JsonNode* predecessor = document.node(predecessorId);
            if (!predecessor || predecessor->floor != stock->floor) continue;

            const double directionX = prePoint->position.x - predecessor->position.x;
            const double directionY = prePoint->position.y - predecessor->position.y;
            const double length = std::hypot(directionX, directionY);
            if (length <= 1e-6) continue;
            const double unitX = directionX / length;
            const double unitY = directionY / length;
            const double leftX = -unitY;
            const double leftY = unitX;
            const double stockX = stock->position.x - prePoint->position.x;
            const double stockY = stock->position.y - prePoint->position.y;
            const double side = stockX * leftX + stockY * leftY;
            if (std::abs(side) <= 1e-6) continue;
            const double normalX = side > 0.0 ? leftX : -leftX;
            const double normalY = side > 0.0 ? leftY : -leftY;

            jsonv2::JsonPoint a = prePoint->position;
            a.x -= unitX * (diagonalDistance + longitudinalDistance);
            a.y -= unitY * (diagonalDistance + longitudinalDistance);
            jsonv2::JsonPoint b = prePoint->position;
            b.x -= unitX * longitudinalDistance;
            b.y -= unitY * longitudinalDistance;
            b.x += normalX * lateralDistance;
            b.y += normalY * lateralDistance;
            jsonv2::JsonPoint c = prePoint->position;
            c.x += normalX * lateralDistance;
            c.y += normalY * lateralDistance;
            const QString key = predecessorId + QLatin1Char('\n') + prePointId;
            if (seen.contains(key)) continue;
            seen.insert(key);
            paths.push_back({a, b, c, stock->position});
        }
    }
    return paths;
}

QWidget* createEdgeTypeSelector(QWidget* parent, const QStringList& selectedTypes) {
    auto* selector = new QWidget(parent);
    selector->setObjectName(QStringLiteral("edgeTypeSelector"));
    selector->setStyleSheet(QStringLiteral(
        "QWidget#edgeTypeSelector { background: transparent; border: none; }"));
    auto* layout = new QVBoxLayout(selector);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    for (const jsonv2::JsonEdgeTypeDescriptor& option : jsonv2::jsonEdgeTypeDescriptors()) {
        auto* checkBox = new QCheckBox(
            QStringLiteral("%1  (%2)").arg(option.displayName, option.key), selector);
        checkBox->setProperty("edgeType", option.key);
        checkBox->setChecked(selectedTypes.contains(option.key));
        layout->addWidget(checkBox);
    }
    return selector;
}

QStringList checkedEdgeTypes(const QWidget* selector) {
    QStringList types;
    if (!selector) return types;
    for (const QCheckBox* checkBox : selector->findChildren<QCheckBox*>()) {
        if (checkBox->isChecked())
            types.push_back(checkBox->property("edgeType").toString());
    }
    return types;
}

ELogOperation jsonLogOperation(const QString& command) {
    if (command.startsWith(QStringLiteral("添加 JSON 节点")) ||
        command.startsWith(QStringLiteral("批量添加"))) return ELogOperation::STATION_ADD;
    if (command.startsWith(QStringLiteral("删除")) &&
        command.contains(QStringLiteral("JSON 节点"))) return ELogOperation::STATION_DELETE;
    if (command.startsWith(QStringLiteral("删除")) &&
        command.contains(QStringLiteral("路径"))) return ELogOperation::PATH_DELETE;
    if (command.contains(QStringLiteral("添加")) &&
        command.contains(QStringLiteral("属性"))) return ELogOperation::ATTRIBUTE_ADD;
    if (command.startsWith(QStringLiteral("删除")) &&
        command.contains(QStringLiteral("站点属性"))) return ELogOperation::ATTRIBUTE_DELETE;
    if (command.startsWith(QStringLiteral("修改")) &&
        command.contains(QStringLiteral("属性"))) return ELogOperation::ATTRIBUTE_MODIFY;
    if (command.startsWith(QStringLiteral("创建")) &&
        command.contains(QStringLiteral("区域并添加"))) return ELogOperation::REGION_CREATE_ADD;
    if (command.contains(QStringLiteral("区域添加")) ||
        command.contains(QStringLiteral("区域移除"))) return ELogOperation::REGION_LINK;
    if (command.startsWith(QStringLiteral("移动 JSON 节点"))) return ELogOperation::STATION_MOVE;
    if (command.startsWith(QStringLiteral("旋转 JSON 节点"))) return ELogOperation::STATION_POSE_CHANGE;
    if (command.startsWith(QStringLiteral("修改 JSON 节点名称")) ||
        (command.startsWith(QStringLiteral("修改")) &&
         command.contains(QStringLiteral("站点")))) return ELogOperation::STATION_MODIFY;
    if (command.contains(QStringLiteral("创建 JSON 贝塞尔曲线")))
        return ELogOperation::CURVE_PATH_ADD;
    if (command.contains(QStringLiteral("拖动 JSON 贝塞尔控制点")))
        return ELogOperation::PATH_MODIFY;
    if (command.contains(QStringLiteral("JSON 虚拟路径")) ||
        command.contains(QStringLiteral("创建 JSON 路径"))) return ELogOperation::PATH_ADD;
    if (command.startsWith(QStringLiteral("删除 JSON 区域"))) return ELogOperation::REGION_DELETE;
    if (command.startsWith(QStringLiteral("添加 JSON V2 记录")) ||
        command.startsWith(QStringLiteral("复制 JSON V2 记录"))) return ELogOperation::ATTRIBUTE_ADD;
    if (command.startsWith(QStringLiteral("删除 JSON 记录"))) return ELogOperation::ATTRIBUTE_DELETE;
    if (command.startsWith(QStringLiteral("编辑 JSON")) ||
        command.startsWith(QStringLiteral("修改 JSON"))) return ELogOperation::ATTRIBUTE_MODIFY;
    return ELogOperation::OTHER;
}

// 多行错误（例如逐条列出的重复路径）用可滚动详情展示，单行错误保持普通警告框。
void showPathValidationWarning(QWidget* parent, const QString& title, const QString& message) {
    const QString text = message.isEmpty() ? QStringLiteral("无法应用当前路径属性。") : message;
    const int firstBreak = text.indexOf(QLatin1Char('\n'));
    if (firstBreak < 0) {
        QMessageBox::warning(parent, title, text);
        return;
    }

    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto* layout = new QVBoxLayout(&dialog);
    auto* header = new QLabel(text.left(firstBreak), &dialog);
    header->setWordWrap(true);
    QFont headerFont = header->font();
    headerFont.setBold(true);
    header->setFont(headerFont);
    layout->addWidget(header);

    auto* details = new QPlainTextEdit(text.mid(firstBreak + 1), &dialog);
    details->setReadOnly(true);
    QFont monospaceFont = details->font();
    monospaceFont.setStyleHint(QFont::TypeWriter);
    details->setFont(monospaceFont);
    details->setMinimumSize(560, 240);
    layout->addWidget(details, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确定"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    layout->addWidget(buttons);

    const QSize dialogSize = dialog.size().expandedTo(
        dialog.sizeHint().expandedTo(dialog.minimumSize()));
    DialogPresenter::execDetachedAt(&dialog, parent, pathEditDialogPosition(parent, dialogSize));
}

// ==================== 站点对齐 ====================

struct StationAlignPlan {
    bool ok = false;
    bool geometryComputed = false;
    QString error;
    jsonv2::JsonMapDocument alignedDocument;
    QString referenceId;
    QStringList movedIds;
    int changedCount = 0;
    double lineAngleRadians = 0.0;
    bool alignEnabled = true;
    bool spacingEnabled = false;
    double intervalMeters = 0.0;
    // 站点几乎垂直于参考线排布时，纯投影会压到同一点；此时改为转置排布。
    bool transposed = false;
    // 目标站点本来就落在参考直线上（无需移动）。
    bool alreadyOnLine = false;
    // 投影无位移时改用固定间隔重排（保证切换方向可见）。
    bool spacingFallback = false;
};

StationAlignPlan buildStationAlignPlan(const jsonv2::JsonMapDocument& baseline,
                                       const QString& referenceId,
                                       const QStringList& targetIds,
                                       jsonv2::JsonBatchNodeDirection direction,
                                       double customAngleDeg,
                                       bool alignEnabled = true,
                                       bool spacingEnabled = false,
                                       double intervalMeters = 0.0) {
    StationAlignPlan plan;
    plan.alignedDocument = baseline;
    plan.referenceId = referenceId.trimmed();
    plan.alignEnabled = alignEnabled;
    plan.spacingEnabled = spacingEnabled;
    plan.intervalMeters = intervalMeters;
    if (!alignEnabled && !spacingEnabled) {
        plan.error = QStringLiteral(
            "请至少启用「启用对齐」或「启用统一间隔」中的一项。");
        return plan;
    }
    if (plan.referenceId.isEmpty()) {
        plan.error = QStringLiteral("请先指定基准站点 ID。");
        return plan;
    }
    const jsonv2::JsonNode* reference = baseline.node(plan.referenceId);
    if (!reference) {
        plan.error = QStringLiteral("基准站点 %1 不存在。").arg(plan.referenceId);
        return plan;
    }

    QStringList targets;
    for (const QString& raw : targetIds) {
        const QString id = raw.trimmed();
        if (id.isEmpty() || id == plan.referenceId || targets.contains(id)) continue;
        targets.push_back(id);
    }
    if (targets.isEmpty()) {
        plan.error = QStringLiteral("请至少选择一个除基准站点外的目标站点。");
        return plan;
    }

    for (const QString& id : targets) {
        const jsonv2::JsonNode* node = baseline.node(id);
        if (!node) {
            plan.error = QStringLiteral("目标站点 %1 不存在。").arg(id);
            return plan;
        }
        if (node->floor != reference->floor) {
            plan.error = QStringLiteral("站点 %1（楼层 %2）与基准站点 %3（楼层 %4）不在同一楼层。")
                             .arg(id)
                             .arg(node->floor)
                             .arg(plan.referenceId)
                             .arg(reference->floor);
            return plan;
        }
    }

    // 对齐和间隔统一按几何位置排序，不使用输入/选中 ID 顺序；
    // 先按距基准点的距离排序，等距时按方位角确定顺序。
    std::sort(targets.begin(), targets.end(), [&](const QString& lhs, const QString& rhs) {
        const jsonv2::JsonNode* left = baseline.node(lhs);
        const jsonv2::JsonNode* right = baseline.node(rhs);
        const double leftX = left->position.x - reference->position.x;
        const double leftY = left->position.y - reference->position.y;
        const double rightX = right->position.x - reference->position.x;
        const double rightY = right->position.y - reference->position.y;
        const double leftDistance = leftX * leftX + leftY * leftY;
        const double rightDistance = rightX * rightX + rightY * rightY;
        if (leftDistance != rightDistance) return leftDistance < rightDistance;
        const double leftBearing = std::atan2(leftY, leftX);
        const double rightBearing = std::atan2(rightY, rightX);
        if (leftBearing != rightBearing) return leftBearing < rightBearing;
        if (left->position.x != right->position.x) {
            return left->position.x < right->position.x;
        }
        return left->position.y < right->position.y;
    });

    if (direction == jsonv2::JsonBatchNodeDirection::CustomAngle &&
        !std::isfinite(customAngleDeg)) {
        plan.error = QStringLiteral("自定义角度无效。");
        return plan;
    }
    if (spacingEnabled && (!std::isfinite(intervalMeters) || intervalMeters <= 0.0)) {
        plan.error = QStringLiteral("统一间隔必须为大于 0 的数值。");
        return plan;
    }

    // 以基准站点的 8 个方向角变换：基准朝向为 0°，前/后/左/右/四对角叠加相应偏移。
    const double referenceYaw = jsonv2::jsonQuaternionYaw(reference->quaternion);
    plan.lineAngleRadians =
        station_align::lineAngleRadians(referenceYaw, direction, customAngleDeg);

    // 纯投影对齐时，若目标站点几乎垂直于参考线排布（沿线跨度远小于横向跨度），
    // 投影会把它们压到同一段甚至同一点上，视觉上重合。此时改为「列变行」：
    // 把各站点的原横向偏移当作沿线偏移，保持空间顺序。
    bool transpose = false;
    double maxAbsLateral = 0.0;
    if (!spacingEnabled) {
        double minAlong = std::numeric_limits<double>::max();
        double maxAlong = std::numeric_limits<double>::lowest();
        double minLateral = std::numeric_limits<double>::max();
        double maxLateral = std::numeric_limits<double>::lowest();
        for (const QString& id : targets) {
            const jsonv2::JsonNode* node = baseline.node(id);
            if (!node) continue;
            const double along = station_align::alongDistance(
                node->position.x, node->position.y,
                reference->position.x, reference->position.y, plan.lineAngleRadians);
            const double lateral = station_align::lateralOffset(
                node->position.x, node->position.y,
                reference->position.x, reference->position.y, plan.lineAngleRadians);
            minAlong = std::min(minAlong, along);
            maxAlong = std::max(maxAlong, along);
            minLateral = std::min(minLateral, lateral);
            maxLateral = std::max(maxLateral, lateral);
            maxAbsLateral = std::max(maxAbsLateral, std::fabs(lateral));
        }
        const double alongSpread = maxAlong - minAlong;
        const double lateralSpread = maxLateral - minLateral;
        constexpr double kMinAlongSpread = 0.1;   // 沿线跨度小于 0.1 m 视为重合
        constexpr double kAlongSpreadRatio = 0.1;
        transpose = lateralSpread > 1e-6 &&
                    alongSpread <= std::max(kMinAlongSpread,
                                            kAlongSpreadRatio * lateralSpread);
    }
    plan.transposed = transpose;

    // 按当前模式重新放置所有目标站点，并统计实际发生位移的站点。
    auto applyPlacement = [&](bool useSpacing, double interval) {
        plan.alignedDocument = baseline;
        plan.movedIds.clear();
        double previousSourceX = reference->position.x;
        double previousSourceY = reference->position.y;
        double previousPlacedX = reference->position.x;
        double previousPlacedY = reference->position.y;
        double fallbackDirectionX = 1.0;
        double fallbackDirectionY = 0.0;
        bool hasFallbackDirection = false;

        auto spacingSourcePosition = [&](const QString& id, double* x, double* y) {
            const jsonv2::JsonNode* source = baseline.node(id);
            if (!source) return false;
            *x = source->position.x;
            *y = source->position.y;
            if (alignEnabled) {
                station_align::projectPointOntoLine(
                    *x, *y, reference->position.x, reference->position.y,
                    plan.lineAngleRadians);
            }
            return true;
        };

        // 间隔方向沿用几何排序后相邻站点的原始连线，不依赖站点 ID 或方向选择器。
        if (useSpacing) {
            double sourceX = previousSourceX;
            double sourceY = previousSourceY;
            for (const QString& id : targets) {
                if (!spacingSourcePosition(id, &sourceX, &sourceY)) continue;
                const double dx = sourceX - previousSourceX;
                const double dy = sourceY - previousSourceY;
                const double length = std::hypot(dx, dy);
                if (length > 1e-6) {
                    fallbackDirectionX = dx / length;
                    fallbackDirectionY = dy / length;
                    hasFallbackDirection = true;
                    break;
                }
                previousSourceX = sourceX;
                previousSourceY = sourceY;
            }
            previousSourceX = reference->position.x;
            previousSourceY = reference->position.y;
        }

        for (const QString& id : targets) {
            jsonv2::JsonNode* node = plan.alignedDocument.node(id);
            if (!node) continue;
            const double beforeX = node->position.x;
            const double beforeY = node->position.y;
            double spacingDirectionX = fallbackDirectionX;
            double spacingDirectionY = fallbackDirectionY;
            if (useSpacing) {
                double sourceX = 0.0;
                double sourceY = 0.0;
                if (!spacingSourcePosition(id, &sourceX, &sourceY)) continue;
                const double dx = sourceX - previousSourceX;
                const double dy = sourceY - previousSourceY;
                const double length = std::hypot(dx, dy);
                if (length > 1e-6) {
                    spacingDirectionX = dx / length;
                    spacingDirectionY = dy / length;
                    fallbackDirectionX = spacingDirectionX;
                    fallbackDirectionY = spacingDirectionY;
                    hasFallbackDirection = true;
                } else if (!hasFallbackDirection) {
                    spacingDirectionX = 1.0;
                    spacingDirectionY = 0.0;
                }
                node->position.x = previousPlacedX + interval * spacingDirectionX;
                node->position.y = previousPlacedY + interval * spacingDirectionY;
                previousSourceX = sourceX;
                previousSourceY = sourceY;
                previousPlacedX = node->position.x;
                previousPlacedY = node->position.y;
            } else if (transpose) {
                // 取横向距离的绝对值，让排布落在“该方向”一侧：
                // 左侧落在 -X、右侧落在 +X，而不是两侧都挤到同一侧。
                const double lateral = std::fabs(station_align::lateralOffset(
                    node->position.x, node->position.y,
                    reference->position.x, reference->position.y, plan.lineAngleRadians));
                station_align::placeAtAlongDistance(
                    node->position.x, node->position.y,
                    reference->position.x, reference->position.y, plan.lineAngleRadians,
                    lateral, false);
            } else {
                station_align::projectPointOntoLine(
                    node->position.x, node->position.y,
                    reference->position.x, reference->position.y, plan.lineAngleRadians);
            }
            if (std::hypot(node->position.x - reference->position.x,
                           node->position.y - reference->position.y) <= 1e-6) {
                if (useSpacing) {
                    node->position.x = previousPlacedX - interval * spacingDirectionX;
                    node->position.y = previousPlacedY - interval * spacingDirectionY;
                } else {
                    const double originalDistance = std::hypot(
                        beforeX - reference->position.x, beforeY - reference->position.y);
                    station_align::placeAtAlongDistance(
                        node->position.x, node->position.y,
                        reference->position.x, reference->position.y, plan.lineAngleRadians,
                        std::max(originalDistance, 0.1), false);
                }
                previousPlacedX = node->position.x;
                previousPlacedY = node->position.y;
            }
            if (std::fabs(node->position.x - beforeX) > 1e-6 ||
                std::fabs(node->position.y - beforeY) > 1e-6) {
                plan.movedIds.push_back(id);
            }
        }

        // The reference is an anchor, never an output of alignment or spacing.
        jsonv2::JsonNode* plannedReference = plan.alignedDocument.node(plan.referenceId);
        if (plannedReference) {
            plannedReference->position = reference->position;
            plannedReference->quaternion = reference->quaternion;
        }
    };

    applyPlacement(spacingEnabled, intervalMeters);

    // 站点本来就在该方向的直线上时，纯投影不会有任何位移，切换方向看不到效果。
    // 此时按「固定间隔」从基准站点起沿该方向重新排布，保证方向选择总有明确结果。
    if (plan.movedIds.isEmpty() && !spacingEnabled && intervalMeters > 0.0) {
        applyPlacement(true, intervalMeters);
        plan.spacingFallback = !plan.movedIds.isEmpty();
    }

    plan.geometryComputed = true;
    plan.changedCount = plan.movedIds.size();
    if (plan.movedIds.isEmpty()) {
        if (!spacingEnabled && maxAbsLateral <= 1e-6) {
            plan.alreadyOnLine = true;
            plan.error = QStringLiteral("站点已在该方向的直线上，且与固定间隔一致，无需移动。");
        } else {
            plan.error = QStringLiteral("无需调整：所有目标站点已在目标位置。");
        }
        return plan;
    }
    plan.ok = true;
    return plan;
}

bool commitStationAlignPlan(jsonv2::JsonMapService* service, const StationAlignPlan& plan) {
    if (!service || !plan.ok || plan.movedIds.isEmpty() ||
        plan.movedIds.contains(plan.referenceId)) {
        return false;
    }
    service->previewDocument(plan.alignedDocument);
    QString mergeKey = QStringLiteral("stationAlign:");
    for (const QString& id : plan.movedIds) mergeKey += id + QLatin1Char(',');
    service->commitPreviewNodeTransforms(
        plan.movedIds,
        QStringLiteral("对齐 JSON 站点（基准 %1）").arg(plan.referenceId),
        mergeKey);
    return true;
}

/**
 * @brief 站点对齐弹窗（文件私有，无 Q_OBJECT，仅用 lambda 连接）。
 *
 * 始终以打开弹窗时的 baseline 快照重算，预览只改 service_ 的 document_，
 * 取消/关闭/Esc 时还原 baseline，应用时交给 applyHandler_ 提交撤销栈。
 */
class StationAlignDialog : public QDialog {
public:
    using ApplyHandler = std::function<bool(const StationAlignPlan&, QString*)>;

    StationAlignDialog(jsonv2::JsonMapService* service,
                       const jsonv2::JsonMapDocument& baseline,
                       QStringList selectedIds,
                       ApplyHandler applyHandler,
                       QWidget* source)
        : QDialog(source),
          service_(service),
          baseline_(baseline),
          selectedIds_(std::move(selectedIds)),
          applyHandler_(std::move(applyHandler)) {
        setObjectName(QStringLiteral("stationAlignDialog"));
        setWindowTitle(QStringLiteral("站点对齐"));
        setMinimumSize(680, 460);
        setSizeGripEnabled(true);
        buildUi();
        refresh();
    }

    ~StationAlignDialog() override { restoreBaseline(); }

    void reject() override {
        restoreBaseline();
        QDialog::reject();
    }

private:
    void buildUi() {
        auto* root = new QVBoxLayout(this);

        tabs_ = new QTabWidget(this);
        tabs_->setObjectName(QStringLiteral("stationAlignModeTabs"));

        // ---------- 模式1：选择站点 ----------
        auto* selectionPage = new QWidget(tabs_);
        auto* selectionLayout = new QVBoxLayout(selectionPage);
        selectionSummary_ = new QLabel(selectionPage);
        selectionSummary_->setWordWrap(true);
        selectionLayout->addWidget(selectionSummary_);

        auto* selectionForm = new QFormLayout();
        referenceCombo_ = new QComboBox(selectionPage);
        referenceCombo_->setObjectName(QStringLiteral("stationAlignReferenceCombo"));
        referenceCombo_->setEditable(true);
        referenceCombo_->setInsertPolicy(QComboBox::NoInsert);
        referenceCombo_->setMinimumWidth(260);
        for (const QString& id : selectedIds_) {
            referenceCombo_->addItem(id, id);
            const jsonv2::JsonNode* node = baseline_.node(id);
            if (node && !node->name.isEmpty()) {
                referenceCombo_->setItemData(referenceCombo_->count() - 1,
                                             node->name, Qt::ToolTipRole);
            }
        }
        if (referenceCombo_->count() > 0) referenceCombo_->setCurrentIndex(0);
        selectionForm->addRow(QStringLiteral("基准站点 ID"), referenceCombo_);
        referenceInfo_ = new QLabel(selectionPage);
        referenceInfo_->setWordWrap(true);
        referenceInfo_->setStyleSheet(QStringLiteral("color: #b8d8ff;"));
        selectionForm->addRow(QStringLiteral("基准信息"), referenceInfo_);
        selectionLayout->addLayout(selectionForm);
        selectionLayout->addStretch();
        tabs_->addTab(selectionPage, QStringLiteral("选择站点"));

        // ---------- 模式2：输入站点 ----------
        auto* inputPage = new QWidget(tabs_);
        auto* inputLayout = new QVBoxLayout(inputPage);
        auto* inputForm = new QFormLayout();
        referenceEdit_ = new QLineEdit(inputPage);
        referenceEdit_->setObjectName(QStringLiteral("stationAlignReferenceEdit"));
        referenceEdit_->setPlaceholderText(QStringLiteral("例如 N001"));
        targetsEdit_ = new QLineEdit(inputPage);
        targetsEdit_->setObjectName(QStringLiteral("stationAlignTargetsEdit"));
        targetsEdit_->setPlaceholderText(QStringLiteral("例如 N002 N003，N004、N005"));
        inputForm->addRow(QStringLiteral("基准站点 ID"), referenceEdit_);
        inputForm->addRow(QStringLiteral("目标站点 ID"), targetsEdit_);
        inputLayout->addLayout(inputForm);
        auto* inputHint = new QLabel(
            QStringLiteral("目标站点可用英文/中文逗号、空格、顿号或分号分隔。"), inputPage);
        inputHint->setWordWrap(true);
        inputHint->setStyleSheet(QStringLiteral("color: #aaaaaa;"));
        inputLayout->addWidget(inputHint);
        referenceInfoInput_ = new QLabel(inputPage);
        referenceInfoInput_->setWordWrap(true);
        referenceInfoInput_->setStyleSheet(QStringLiteral("color: #b8d8ff;"));
        inputLayout->addWidget(referenceInfoInput_);
        inputLayout->addStretch();
        tabs_->addTab(inputPage, QStringLiteral("输入站点"));

        root->addWidget(tabs_);

        // ---------- 对齐参数 ----------
        auto* params = new QGroupBox(QStringLiteral("对齐参数"), this);
        auto* paramsLayout = new QVBoxLayout(params);
        auto* paramsForm = new QFormLayout();
        alignEnableCheck_ = new QCheckBox(QStringLiteral("启用对齐"), params);
        alignEnableCheck_->setObjectName(QStringLiteral("stationAlignEnableCheck"));
        alignEnableCheck_->setChecked(false);
        alignEnableCheck_->setFixedHeight(23);
        alignEnableCheck_->setToolTip(QStringLiteral(
            "把站点沿垂直方向投影到参考直线上；与「统一间隔」互不影响。"));
        directionCombo_ = new QComboBox(params);
        directionCombo_->setObjectName(QStringLiteral("stationAlignDirectionCombo"));
        const QVector<QPair<QString, jsonv2::JsonBatchNodeDirection>> directions{
            {QStringLiteral("前方"), jsonv2::JsonBatchNodeDirection::Forward},
            {QStringLiteral("后方"), jsonv2::JsonBatchNodeDirection::Backward},
            {QStringLiteral("左侧"), jsonv2::JsonBatchNodeDirection::Left},
            {QStringLiteral("右侧"), jsonv2::JsonBatchNodeDirection::Right},
            {QStringLiteral("左前"), jsonv2::JsonBatchNodeDirection::ForwardLeft},
            {QStringLiteral("右前"), jsonv2::JsonBatchNodeDirection::ForwardRight},
            {QStringLiteral("左后"), jsonv2::JsonBatchNodeDirection::BackwardLeft},
            {QStringLiteral("右后"), jsonv2::JsonBatchNodeDirection::BackwardRight},
        };
        for (const auto& entry : directions) {
            directionCombo_->addItem(entry.first, static_cast<int>(entry.second));
        }
        directionCombo_->setFixedHeight(23);
        // 「基准朝向」「直线角度」保留对象与数值更新逻辑，但默认隐藏不显示。
        referenceYaw_ = new QLabel(params);
        referenceYaw_->setObjectName(QStringLiteral("stationAlignReferenceYaw"));
        referenceYaw_->hide();
        lineAngleInfo_ = new QLabel(params);
        lineAngleInfo_->setObjectName(QStringLiteral("stationAlignLineAngleInfo"));
        lineAngleInfo_->setStyleSheet(QStringLiteral("color: #b8d8ff;"));
        lineAngleInfo_->hide();
        previewCheck_ = new QCheckBox(QStringLiteral("在地图上预览对齐效果"), params);
        previewCheck_->setObjectName(QStringLiteral("stationAlignPreviewCheck"));
        previewCheck_->setChecked(false);
        previewCheck_->setFixedHeight(23);
        paramsForm->addRow(QString(), alignEnableCheck_);
        directionCombo_->setToolTip(QStringLiteral(
            "以基准站点朝向为 0° 的 8 个方向角：前 0°、后 180°、左 +90°、右 -90°，斜向 ±45°/±135°。"));
        paramsForm->addRow(QStringLiteral("对齐方向"), directionCombo_);
        // 这两行不加入表单布局：需要恢复显示时把下面两行取消注释即可。
        // paramsForm->addRow(QStringLiteral("基准朝向"), referenceYaw_);
        // paramsForm->addRow(QStringLiteral("直线角度"), lineAngleInfo_);
        paramsForm->addRow(QString(), previewCheck_);

        // ---------- 间隔（并入「对齐参数」分组） ----------
        spacingCheck_ = new QCheckBox(QStringLiteral("启用统一间隔"), params);
        spacingCheck_->setObjectName(QStringLiteral("stationAlignSpacingCheck"));
        spacingCheck_->setFixedHeight(23);
        spacingEdit_ = new QDoubleSpinBox(params);
        spacingEdit_->setObjectName(QStringLiteral("stationAlignSpacingEdit"));
        spacingEdit_->setRange(0.1, 100.0);
        spacingEdit_->setDecimals(2);
        spacingEdit_->setSingleStep(0.5);
        spacingEdit_->setSuffix(QStringLiteral(" m"));
        spacingEdit_->setValue(2.0);
        spacingEdit_->setEnabled(false);
        spacingEdit_->setFixedHeight(23);
        spacingPreviewCheck_ = new QCheckBox(QStringLiteral("在地图上预览间隔效果"), params);
        spacingPreviewCheck_->setObjectName(QStringLiteral("stationAlignSpacingPreviewCheck"));
        spacingPreviewCheck_->setChecked(false);
        spacingPreviewCheck_->setFixedHeight(23);
        paramsForm->addRow(QString(), spacingCheck_);
        paramsForm->addRow(QStringLiteral("固定间隔"), spacingEdit_);
        paramsForm->addRow(QString(), spacingPreviewCheck_);
        paramsLayout->addLayout(paramsForm);

        auto* spacingHint = new QLabel(
            QStringLiteral(
                "依据站点相对基准点的位置排序，从近到远调整间距；不受站点 ID、输入顺序或对齐方向选项影响。"),
            params);
        spacingHint->setWordWrap(true);
        spacingHint->setStyleSheet(QStringLiteral("color: #aaaaaa;"));
        paramsLayout->addWidget(spacingHint);
        root->addWidget(params);

        root->addStretch(1);

        validationLabel_ = new QLabel(this);
        validationLabel_->setObjectName(QStringLiteral("stationAlignValidationLabel"));
        validationLabel_->setWordWrap(true);
        root->addWidget(validationLabel_);

        buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                        Qt::Horizontal, this);
        QPushButton* applyButton = buttons_->button(QDialogButtonBox::Ok);
        applyButton->setText(QStringLiteral("应用对齐"));
        applyButton->setObjectName(QStringLiteral("stationAlignApplyButton"));
        QPushButton* cancelButton = buttons_->button(QDialogButtonBox::Cancel);
        cancelButton->setText(QStringLiteral("取消"));
        cancelButton->setObjectName(QStringLiteral("stationAlignCancelButton"));
        root->addWidget(buttons_);

        connect(cancelButton, &QPushButton::clicked, this, [this]() { reject(); });
        connect(applyButton, &QPushButton::clicked, this, [this]() { applyAlignment(); });

        refreshTimer_ = new QTimer(this);
        refreshTimer_->setSingleShot(true);
        refreshTimer_->setInterval(120);
        connect(refreshTimer_, &QTimer::timeout, this, [this]() { refresh(); });
        auto schedule = [this]() {
            if (refreshTimer_) refreshTimer_->start();
        };

        connect(tabs_, &QTabWidget::currentChanged, this,
                [this, schedule](int index) {
                    // 切到输入模式时用当前选区做默认值，避免重复录入。
                    if (index == 1 && referenceEdit_ && targetsEdit_) {
                        if (referenceEdit_->text().trimmed().isEmpty() && referenceCombo_) {
                            referenceEdit_->setText(
                                referenceCombo_->currentText().trimmed());
                        }
                        if (targetsEdit_->text().trimmed().isEmpty()) {
                            const QString referenceId =
                                referenceEdit_->text().trimmed();
                            QStringList targets;
                            for (const QString& id : selectedIds_) {
                                if (id != referenceId) targets.push_back(id);
                            }
                            targetsEdit_->setText(targets.join(QLatin1Char(' ')));
                        }
                    }
                    schedule();
                });
        connect(referenceCombo_, &QComboBox::currentTextChanged, this,
                [schedule](const QString&) { schedule(); });
        connect(referenceCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [schedule](int) { schedule(); });
        connect(referenceEdit_, &QLineEdit::textChanged, this,
                [schedule](const QString&) { schedule(); });
        connect(targetsEdit_, &QLineEdit::textChanged, this,
                [schedule](const QString&) { schedule(); });
        connect(directionCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this, schedule](int) {
                    updateControlState();
                    schedule();
                });
        connect(alignEnableCheck_, &QCheckBox::toggled, this,
                [this, schedule](bool) {
                    updateControlState();
                    schedule();
                });
        connect(spacingCheck_, &QCheckBox::toggled, this,
                [this, schedule](bool) {
                    updateControlState();
                    schedule();
                });
        connect(spacingEdit_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                [schedule](double) { schedule(); });
        connect(previewCheck_, &QCheckBox::toggled, this,
                [this](bool) { refresh(); });
        connect(spacingPreviewCheck_, &QCheckBox::toggled, this,
                [this](bool) { refresh(); });
        updateControlState();
    }

    void updateControlState() {
        const bool alignEnabled = !alignEnableCheck_ || alignEnableCheck_->isChecked();
        const bool spacingEnabled = spacingCheck_ && spacingCheck_->isChecked();
        // 方向始终可选：切换方向本身就应该刷新预览与校验提示。
        if (directionCombo_) directionCombo_->setEnabled(true);
        if (spacingEdit_) spacingEdit_->setEnabled(spacingEnabled);
        // 预览开关只对已启用的操作有意义，未启用时置灰。
        if (previewCheck_) previewCheck_->setEnabled(alignEnabled);
        if (spacingPreviewCheck_) spacingPreviewCheck_->setEnabled(spacingEnabled);
    }

    jsonv2::JsonBatchNodeDirection currentDirection() const {
        if (!directionCombo_) return jsonv2::JsonBatchNodeDirection::Forward;
        return static_cast<jsonv2::JsonBatchNodeDirection>(
            directionCombo_->currentData().toInt());
    }

    QString currentReferenceId() const {
        if (tabs_ && tabs_->currentIndex() == 1) {
            return referenceEdit_ ? referenceEdit_->text().trimmed() : QString();
        }
        return referenceCombo_ ? referenceCombo_->currentText().trimmed() : QString();
    }

    QStringList currentTargetIds() const {
        if (tabs_ && tabs_->currentIndex() == 1) {
            return targetsEdit_
                       ? JsonEditorWidget::parseStationIdInput(targetsEdit_->text())
                       : QStringList();
        }
        return selectedIds_;
    }

    void refresh() {
        if (!tabs_) return;

        const bool inputMode = tabs_->currentIndex() == 1;
        selectionSummary_->setText(
            selectedIds_.isEmpty()
                ? QStringLiteral("画布当前未选中站点。可切换到「输入站点」模式手动输入。")
                : QStringLiteral("画布已选中 %1 个站点；基准站点可下拉选择，也可直接输入任意站点 ID。")
                      .arg(selectedIds_.size()));

        const QString referenceId = currentReferenceId();
        const QStringList targets = currentTargetIds();
        updateReferenceInfo(referenceId);
        updateLineAngleInfo(referenceId);
        updateControlState();

        const bool alignEnabled = !alignEnableCheck_ || alignEnableCheck_->isChecked();
        const bool spacingEnabled = spacingCheck_ && spacingCheck_->isChecked();
        const double intervalMeters = spacingEdit_ ? spacingEdit_->value() : 0.0;
        const bool hasSelection = inputMode || !selectedIds_.isEmpty();

        StationAlignPlan plan;
        if (!hasSelection) {
            plan.error = QStringLiteral("画布当前未选中站点。");
        } else {
            plan = buildStationAlignPlan(baseline_, referenceId, targets,
                                         currentDirection(), 0.0,
                                         alignEnabled, spacingEnabled, intervalMeters);
        }
        currentPlan_ = plan;

        // 预览：对齐与间隔相互独立，只叠加「已启用且勾选预览」的变换。
        const bool alignPreview =
            alignEnabled && previewCheck_ && previewCheck_->isChecked();
        const bool spacingPreview =
            spacingEnabled && spacingPreviewCheck_ && spacingPreviewCheck_->isChecked();
        StationAlignPlan previewPlan;
        if (hasSelection && (alignPreview || spacingPreview)) {
            previewPlan = buildStationAlignPlan(baseline_, referenceId, targets,
                                                currentDirection(), 0.0,
                                                alignPreview, spacingPreview,
                                                intervalMeters);
        }
        if (previewPlan.ok) {
            service_->previewDocument(previewPlan.alignedDocument);
            previewActive_ = true;
        } else {
            restoreBaseline();
        }

        QPushButton* applyButton = buttons_ ? buttons_->button(QDialogButtonBox::Ok) : nullptr;
        if (plan.ok) {
            QStringList notes;
            notes << (alignEnabled ? QStringLiteral("投影对齐")
                                   : QStringLiteral("不投影"));
            notes << (spacingEnabled
                          ? QStringLiteral("统一间隔 %1 m").arg(intervalMeters, 0, 'f', 2)
                          : QStringLiteral("不统一间隔"));
            if (plan.transposed) notes << QStringLiteral("已转为横向排布");
            if (plan.spacingFallback) {
                notes << QStringLiteral("原位置已对齐，改按固定间隔重排");
            }
            validationLabel_->setStyleSheet(QStringLiteral("color: #70c070;"));
            validationLabel_->setText(
                QStringLiteral("将移动 %1 个站点（基准 %2；%3）。")
                    .arg(plan.changedCount)
                    .arg(plan.referenceId)
                    .arg(notes.join(QStringLiteral("，"))));
            if (applyButton) applyButton->setEnabled(true);
        } else {
            QString message = plan.error.isEmpty()
                                  ? QStringLiteral("当前参数无法应用对齐。")
                                  : plan.error;
            if (plan.alreadyOnLine) {
                message += QStringLiteral("（方向：%1；如需沿该方向重新排布间距，请启用统一间隔）")
                               .arg(directionCombo_ ? directionCombo_->currentText()
                                                    : QString());
            }
            validationLabel_->setStyleSheet(QStringLiteral("color: #e07070;"));
            validationLabel_->setText(message);
            if (applyButton) applyButton->setEnabled(false);
        }
    }

    void updateLineAngleInfo(const QString& referenceId) {
        if (!lineAngleInfo_) return;
        if (referenceId.isEmpty() || !directionCombo_) {
            lineAngleInfo_->setText(QStringLiteral("—"));
            return;
        }
        const jsonv2::JsonNode* node = baseline_.node(referenceId);
        if (!node) {
            lineAngleInfo_->setText(QStringLiteral("—"));
            return;
        }
        // 基准朝向 + 方向偏移角 = 参考直线的地图绝对角。
        const double yaw = jsonv2::jsonQuaternionYaw(node->quaternion);
        const double offset = station_align::directionOffsetDegrees(currentDirection());
        lineAngleInfo_->setText(QStringLiteral("%1°（基准朝向 %2° %3 %4°）")
                                    .arg((yaw + offset * station_align::kPi / 180.0) *
                                             180.0 / station_align::kPi,
                                         0, 'f', 1)
                                    .arg(yaw * 180.0 / station_align::kPi, 0, 'f', 1)
                                    .arg(offset >= 0.0 ? QStringLiteral("+")
                                                       : QStringLiteral("−"))
                                    .arg(std::fabs(offset), 0, 'f', 0));
    }

    void updateReferenceInfo(const QString& referenceId) {
        const jsonv2::JsonNode* node = baseline_.node(referenceId);
        QString text;
        if (referenceId.isEmpty()) {
            text = QStringLiteral("未指定基准站点。");
        } else if (!node) {
            text = QStringLiteral("基准站点 %1 不存在。").arg(referenceId);
        } else {
            const double yawDeg =
                jsonv2::jsonQuaternionYaw(node->quaternion) * 180.0 / station_align::kPi;
            text = QStringLiteral("%1  楼层 %2  X %3  Y %4  Z %5  朝向 %6°")
                       .arg(node->name.isEmpty() ? node->id : node->name)
                       .arg(node->floor)
                       .arg(node->position.x, 0, 'f', 3)
                       .arg(node->position.y, 0, 'f', 3)
                       .arg(node->position.z, 0, 'f', 3)
                       .arg(yawDeg, 0, 'f', 1);
        }
        if (referenceInfo_) referenceInfo_->setText(text);
        if (referenceInfoInput_) referenceInfoInput_->setText(text);
        if (referenceYaw_) {
            referenceYaw_->setText(
                node ? QStringLiteral("%1°").arg(
                           jsonv2::jsonQuaternionYaw(node->quaternion) * 180.0 /
                               station_align::kPi,
                           0, 'f', 1)
                     : QStringLiteral("—"));
        }
    }

    void applyAlignment() {
        if (alignEnableCheck_ && alignEnableCheck_->isChecked() &&
            spacingCheck_ && spacingCheck_->isChecked()) {
            QMessageBox::warning(
                this, QStringLiteral("操作限制"),
                QStringLiteral("只允许一次操作：请仅启用对齐或统一间隔中的一项。"));
            return;
        }

        // 先用最新输入重算一次，确保预览、校验与应用内容一致。
        refresh();
        const StationAlignPlan plan = currentPlan_;
        if (!plan.ok) return;

        QString error;
        if (!applyHandler_ || !applyHandler_(plan, &error)) {
            validationLabel_->setStyleSheet(QStringLiteral("color: #e07070;"));
            validationLabel_->setText(
                error.isEmpty() ? QStringLiteral("提交对齐结果失败。") : error);
            return;
        }
        previewActive_ = false;
        QDialog::accept();
    }

    void restoreBaseline() {
        if (!previewActive_ || !service_) return;
        previewActive_ = false;
        service_->previewDocument(baseline_);
    }

    jsonv2::JsonMapService* service_ = nullptr;
    jsonv2::JsonMapDocument baseline_;
    QStringList selectedIds_;
    ApplyHandler applyHandler_;

    QTabWidget* tabs_ = nullptr;
    QLabel* selectionSummary_ = nullptr;
    QComboBox* referenceCombo_ = nullptr;
    QLabel* referenceInfo_ = nullptr;
    QLineEdit* referenceEdit_ = nullptr;
    QLineEdit* targetsEdit_ = nullptr;
    QLabel* referenceInfoInput_ = nullptr;
    QComboBox* directionCombo_ = nullptr;
    QLabel* referenceYaw_ = nullptr;
    QLabel* lineAngleInfo_ = nullptr;
    QCheckBox* alignEnableCheck_ = nullptr;
    QCheckBox* previewCheck_ = nullptr;
    QCheckBox* spacingCheck_ = nullptr;
    QDoubleSpinBox* spacingEdit_ = nullptr;
    QCheckBox* spacingPreviewCheck_ = nullptr;
    QLabel* validationLabel_ = nullptr;
    QDialogButtonBox* buttons_ = nullptr;
    QTimer* refreshTimer_ = nullptr;
    StationAlignPlan currentPlan_;
    bool previewActive_ = false;
};

}  // namespace

class JsonVehiclePoseProvider {
public:
    JsonVehiclePoseProvider() {
        if (ros::isInitialized()) {
            subscriber_ = nodeHandle_.subscribe<geometry_msgs::PoseStamped>(
                "/current_pose", 10, &JsonVehiclePoseProvider::onPose, this,
                ros::TransportHints().tcpNoDelay());
        }
    }

    bool pose(geometry_msgs::Pose* result) const {
        QMutexLocker locker(&mutex_);
        if (!valid_) return false;
        if (result) *result = pose_;
        return true;
    }

private:
    void onPose(const geometry_msgs::PoseStamped::ConstPtr& message) {
        QMutexLocker locker(&mutex_);
        pose_ = message->pose;
        valid_ = true;
    }

    ros::NodeHandle nodeHandle_;
    ros::Subscriber subscriber_;
    mutable QMutex mutex_;
    geometry_msgs::Pose pose_;
    bool valid_ = false;
};

class JsonRecordPropertyEditor : public QWidget {
public:
    using ApplyCallback = std::function<bool(const QString&, int, const QJsonObject&,
                                             const QJsonObject&)>;

    explicit JsonRecordPropertyEditor(QWidget* parent = nullptr)
        : QWidget(parent) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        tabs_ = new QTabWidget(this);
        structured_ = new QWidget(tabs_);
        structuredLayout_ = new QVBoxLayout(structured_);
        structuredLayout_->setContentsMargins(4, 4, 4, 4);
        tabs_->addTab(structured_, QStringLiteral("结构化属性"));
        layout->addWidget(tabs_, 1);

        auto* buttons = new QHBoxLayout();
        buttons->addStretch();
        applyButton_ = createChromeButton(QStringLiteral("应用属性"), this);
        buttons->addWidget(applyButton_);
        layout->addLayout(buttons);
        connect(applyButton_, &QPushButton::clicked, this, [this]() {
            if (applyCurrent() && appliedCallback_) appliedCallback_();
        });
    }

    void setApplyCallback(ApplyCallback callback) { callback_ = std::move(callback); }
    void setAppliedCallback(std::function<void()> callback) {
        appliedCallback_ = std::move(callback);
    }
    void setApplyButtonText(const QString& text) { applyButton_->setText(text); }

    // 避障虚线预览回调：编辑 edges.json 的避障参数时实时刷新地图。
    void setAvoidancePreviewCallback(std::function<void()> callback) {
        avoidancePreviewCallback_ = std::move(callback);
    }

    bool avoidancePresent() const {
        return avoidancePresent_ && avoidancePresent_->isChecked();
    }

    jsonv2::JsonAvoidance avoidanceDraft() const {
        jsonv2::JsonAvoidance avoidance;
        if (!avoidanceEnabled_ || avoidanceValues_.size() < 4) return avoidance;
        avoidance.enabled = avoidanceEnabled_->isChecked();
        avoidance.left = avoidanceValues_.at(0)->value();
        avoidance.right = avoidanceValues_.at(1)->value();
        avoidance.front = avoidanceValues_.at(2)->value();
        avoidance.rear = avoidanceValues_.at(3)->value();
        return avoidance;
    }

    void setReadOnly(bool readOnly) {
        readOnly_ = readOnly;
        applyReadOnlyState();
    }

    void load(const QString& fileName, int index, const QJsonObject& object) {
        fileName_ = fileName;
        index_ = index;
        object_ = object;
        rebuildForm();
    }

    void clearRecord() {
        fileName_.clear();
        index_ = -1;
        object_ = QJsonObject();
        rebuildForm();
    }

private:
    static QJsonValue nestedValue(const QJsonObject& object, const QString& group,
                                  const QString& key) {
        return group.isEmpty() ? object.value(key) : object.value(group).toObject().value(key);
    }

    static void setNestedValue(QJsonObject* object, const QString& group,
                               const QString& key, const QJsonValue& value) {
        if (group.isEmpty()) {
            (*object)[key] = value;
            return;
        }
        QJsonObject nested = object->value(group).toObject();
        nested[key] = value;
        (*object)[group] = nested;
    }

    void clearForm() {
        while (QLayoutItem* item = structuredLayout_->takeAt(0)) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }
        writers_.clear();
        avoidancePresent_ = nullptr;
        avoidanceEnabled_ = nullptr;
        avoidanceValues_.clear();
    }

    QLineEdit* addText(QFormLayout* form, const QString& label, const QString& key,
                       const QString& group = QString(), bool readOnly = false) {
        auto* edit = new QLineEdit(structured_);
        edit->setText(nestedValue(object_, group, key).toVariant().toString());
        edit->setReadOnly(readOnly);
        form->addRow(label, edit);
        if (!readOnly) {
            writers_.push_back([edit, group, key](QJsonObject* object) {
                setNestedValue(object, group, key, edit->text());
            });
        }
        return edit;
    }

    QDoubleSpinBox* addNumber(QFormLayout* form, const QString& label, const QString& key,
                              const QString& group = QString(), double minimum = -1000000.0,
                              double maximum = 1000000.0) {
        auto* edit = new QDoubleSpinBox(structured_);
        edit->setDecimals(6);
        edit->setRange(minimum, maximum);
        edit->setValue(nestedValue(object_, group, key).toDouble());
        form->addRow(label, edit);
        writers_.push_back([edit, group, key](QJsonObject* object) {
            setNestedValue(object, group, key, edit->value());
        });
        return edit;
    }

    QSpinBox* addInteger(QFormLayout* form, const QString& label, const QString& key,
                         const QString& group = QString()) {
        auto* edit = new QSpinBox(structured_);
        edit->setRange(-1000000, 1000000);
        edit->setValue(nestedValue(object_, group, key).toInt());
        form->addRow(label, edit);
        writers_.push_back([edit, group, key](QJsonObject* object) {
            setNestedValue(object, group, key, edit->value());
        });
        return edit;
    }

    QComboBox* addChoice(QFormLayout* form, const QString& label, const QString& key,
                         const QStringList& choices) {
        auto* edit = new QComboBox(structured_);
        edit->addItems(choices);
        const QString current = object_.value(key).toString();
        if (edit->findText(current) < 0 && !current.isEmpty()) edit->addItem(current);
        edit->setCurrentText(current);
        form->addRow(label, edit);
        writers_.push_back([edit, key](QJsonObject* object) { (*object)[key] = edit->currentText(); });
        return edit;
    }

    // 感知配置等嵌套字段使用：带 group 的下拉选择，保留 JSON 中已有的旧值。
    QComboBox* addChoiceGrouped(QFormLayout* form, const QString& label, const QString& key,
                                const QString& group) {
        auto* edit = new QComboBox(structured_);
        edit->setEditable(false);
        const PerceptionProfileCatalogResult catalog = loadDefaultPerceptionProfileCatalog();
        edit->addItems(catalog.profileIds);
        const QString current = nestedValue(object_, group, key).toString();
        selectOrAddProfileValue(edit, current);
        if (current.isEmpty() && edit->count() > 0) edit->setCurrentIndex(0);
        addCustomProfileAction(edit, this);
        form->addRow(label, edit);
        writers_.push_back([edit, group, key](QJsonObject* object) {
            setNestedValue(object, group, key, edit->currentText());
        });
        return edit;
    }

    QCheckBox* addBoolean(QFormLayout* form, const QString& label, const QString& key,
                          const QString& group = QString()) {
        auto* edit = new QCheckBox(structured_);
        edit->setChecked(nestedValue(object_, group, key).toBool());
        form->addRow(label, edit);
        writers_.push_back([edit, group, key](QJsonObject* object) {
            setNestedValue(object, group, key, edit->isChecked());
        });
        return edit;
    }

    QDoubleSpinBox* addOptionalNumber(QFormLayout* form, const QString& label,
                                      const QString& key, double minimum = -1000000.0,
                                      double maximum = 1000000.0) {
        auto* row = new QWidget(structured_);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto* present = new QCheckBox(QStringLiteral("启用"), row);
        auto* edit = new QDoubleSpinBox(row);
        edit->setDecimals(6);
        edit->setRange(minimum, maximum);
        present->setChecked(object_.contains(key));
        edit->setValue(object_.value(key).toDouble());
        edit->setEnabled(present->isChecked());
        connect(present, &QCheckBox::toggled, edit, &QWidget::setEnabled);
        rowLayout->addWidget(present);
        rowLayout->addWidget(edit, 1);
        form->addRow(label, row);
        writers_.push_back([present, edit, key](QJsonObject* object) {
            if (present->isChecked()) (*object)[key] = edit->value();
            else object->remove(key);
        });
        return edit;
    }

    QCheckBox* addOptionalBoolean(QFormLayout* form, const QString& label, const QString& key) {
        auto* row = new QWidget(structured_);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto* present = new QCheckBox(QStringLiteral("启用字段"), row);
        auto* edit = new QCheckBox(QStringLiteral("是"), row);
        present->setChecked(object_.contains(key));
        edit->setChecked(object_.value(key).toBool());
        edit->setEnabled(present->isChecked());
        connect(present, &QCheckBox::toggled, edit, &QWidget::setEnabled);
        rowLayout->addWidget(present);
        rowLayout->addWidget(edit);
        rowLayout->addStretch();
        form->addRow(label, row);
        writers_.push_back([present, edit, key](QJsonObject* object) {
            if (present->isChecked()) (*object)[key] = edit->isChecked();
            else object->remove(key);
        });
        return edit;
    }

    QCheckBox* addObjectPresence(QFormLayout* form, const QString& label,
                                 const QString& key) {
        auto* present = new QCheckBox(QStringLiteral("启用"), structured_);
        present->setChecked(object_.value(key).isObject());
        form->addRow(label, present);
        return present;
    }

    void addObjectPresenceWriter(QCheckBox* present, const QString& key) {
        writers_.push_back([present, key](QJsonObject* object) {
            if (!present->isChecked()) object->remove(key);
        });
    }

    QLineEdit* addStringArray(QFormLayout* form, const QString& label, const QString& key,
                              const QString& group = QString()) {
        QStringList values;
        for (const QJsonValue& value : nestedValue(object_, group, key).toArray())
            values.push_back(value.toString());
        auto* edit = new QLineEdit(values.join(QStringLiteral(", ")), structured_);
        form->addRow(label, edit);
        writers_.push_back([edit, group, key](QJsonObject* object) {
            QJsonArray values;
            for (const QString& value : edit->text().split(QLatin1Char(','), QString::SkipEmptyParts))
                values.append(value.trimmed());
            setNestedValue(object, group, key, values);
        });
        return edit;
    }

    QWidget* addEdgeTypes(QFormLayout* form) {
        QStringList selected;
        for (const QJsonValue& value : object_.value(QStringLiteral("type")).toArray())
            selected.push_back(value.toString());
        auto* selector = createEdgeTypeSelector(structured_, selected);
        form->addRow(QStringLiteral("边类型（可多选）"), selector);
        writers_.push_back([selector](QJsonObject* object) {
            QJsonArray values;
            for (const QString& type : checkedEdgeTypes(selector)) values.append(type);
            (*object)[QStringLiteral("type")] = values;
        });
        return selector;
    }

    JsonValueEditor* addJsonValue(QFormLayout* form, const QString& label,
                                  const QString& key, JsonValueEditor::RootKind kind) {
        auto* editor = new JsonValueEditor(kind, structured_);
        editor->setValue(object_.value(key));
        form->addRow(label, editor);
        writers_.push_back([this, editor, key](QJsonObject* object) {
            QJsonValue value;
            QString error;
            if (!editor->readValue(&value, &error)) {
                writerError_ = error;
                return;
            }
            if ((value.isObject() && value.toObject().isEmpty()) ||
                (value.isArray() && value.toArray().isEmpty())) {
                object->remove(key);
            } else {
                (*object)[key] = value;
            }
        });
        return editor;
    }

    void rebuildForm() {
        clearForm();
        auto* scroll = new QScrollArea(structured_);
        scroll->setWidgetResizable(true);
        auto* content = new QWidget(scroll);
        auto* form = new QFormLayout(content);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

        if (fileName_ == QStringLiteral("nodes.json")) {
            addText(form, QStringLiteral("ID"), QStringLiteral("id"), QString(), true);
            addText(form, QStringLiteral("名称"), QStringLiteral("name"));
            addNumber(form, QStringLiteral("X"), QStringLiteral("x"), QStringLiteral("position"));
            addNumber(form, QStringLiteral("Y"), QStringLiteral("y"), QStringLiteral("position"));
            addNumber(form, QStringLiteral("Z"), QStringLiteral("z"), QStringLiteral("position"));
            addNumber(form, QStringLiteral("Qx"), QStringLiteral("x"), QStringLiteral("quaternion"));
            addNumber(form, QStringLiteral("Qy"), QStringLiteral("y"), QStringLiteral("quaternion"));
            addNumber(form, QStringLiteral("Qz"), QStringLiteral("z"), QStringLiteral("quaternion"));
            addNumber(form, QStringLiteral("Qw"), QStringLiteral("w"), QStringLiteral("quaternion"));
            addInteger(form, QStringLiteral("楼层"), QStringLiteral("floor"));
        } else if (fileName_ == QStringLiteral("edges.json")) {
            addText(form, QStringLiteral("ID"), QStringLiteral("id"), QString(), true);
            addText(form, QStringLiteral("起点"), QStringLiteral("from"));
            addText(form, QStringLiteral("终点"), QStringLiteral("to"));
            addText(form, QStringLiteral("名称"), QStringLiteral("name"));
            addEdgeTypes(form);
            addNumber(form, QStringLiteral("最大速度"), QStringLiteral("maxSpeed"), QString(), 0.0);
            auto* direction = new QComboBox(structured_);
            const bool wasBidirectional = object_.value(QStringLiteral("direction")).toString() ==
                QStringLiteral("BOTH");
            direction->addItem(wasBidirectional
                                   ? QStringLiteral("ONE（拆分为两条独立单向路径）")
                                   : QStringLiteral("ONE（单向通行）"),
                               QStringLiteral("ONE"));
            direction->addItem(wasBidirectional
                                   ? QStringLiteral("BOTH（双向共享属性）")
                                   : QStringLiteral("BOTH（合并为双向共享属性）"),
                               QStringLiteral("BOTH"));
            direction->setCurrentIndex(wasBidirectional ? 1 : 0);
            form->addRow(QStringLiteral("方向"), direction);
            writers_.push_back([direction](QJsonObject* object) {
                (*object)[QStringLiteral("direction")] = direction->currentData().toString();
            });
            addOptionalBoolean(form, QStringLiteral("允许旋转"), QStringLiteral("rotationAllowed"));
            addOptionalNumber(form, QStringLiteral("最大加速度"), QStringLiteral("maxAcceleration"), 0.0);
            addOptionalNumber(form, QStringLiteral("最大减速度"), QStringLiteral("maxDeceleration"), 0.0);
            addOptionalNumber(form, QStringLiteral("最大负载"), QStringLiteral("maxLoad"), 0.0);
            addStringArray(form, QStringLiteral("允许车辆"), QStringLiteral("allowedVehicles"));
            QCheckBox* avoidancePresent = addObjectPresence(
                form, QStringLiteral("避障配置"), QStringLiteral("avoidance"));
            QCheckBox* avoidanceEnabled = addBoolean(
                form, QStringLiteral("启用避障"), QStringLiteral("enabled"), QStringLiteral("avoidance"));
            QVector<QDoubleSpinBox*> avoidanceValues{
                addNumber(form, QStringLiteral("左避障"), QStringLiteral("left"), QStringLiteral("avoidance"), 0.0),
                addNumber(form, QStringLiteral("右避障"), QStringLiteral("right"), QStringLiteral("avoidance"), 0.0),
                addNumber(form, QStringLiteral("前避障"), QStringLiteral("front"), QStringLiteral("avoidance"), 0.0),
                addNumber(form, QStringLiteral("后避障"), QStringLiteral("rear"), QStringLiteral("avoidance"), 0.0)};
            addObjectPresenceWriter(avoidancePresent, QStringLiteral("avoidance"));
            avoidancePresent_ = avoidancePresent;
            avoidanceEnabled_ = avoidanceEnabled;
            avoidanceValues_ = avoidanceValues;
            const auto notifyAvoidance = [this]() {
                if (avoidancePreviewCallback_) avoidancePreviewCallback_();
            };
            connect(avoidancePresent_, &QCheckBox::toggled, this,
                    [notifyAvoidance](bool) { notifyAvoidance(); });
            connect(avoidanceEnabled_, &QCheckBox::toggled, this,
                    [notifyAvoidance](bool) { notifyAvoidance(); });
            for (QDoubleSpinBox* edit : avoidanceValues_) {
                connect(edit, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                        [notifyAvoidance](double) { notifyAvoidance(); });
            }
            QCheckBox* perceptionPresent = addObjectPresence(
                form, QStringLiteral("感知配置开关"), QStringLiteral("perception"));
            addChoiceGrouped(form, QStringLiteral("感知配置"), QStringLiteral("name"),
                             QStringLiteral("perception"));
            addStringArray(form, QStringLiteral("禁用传感器"), QStringLiteral("disabledSensors"), QStringLiteral("perception"));
            addObjectPresenceWriter(perceptionPresent, QStringLiteral("perception"));
            if (object_.value("curve").isObject())
                addNumber(form, QStringLiteral("曲线采样间距"), QStringLiteral("sampleDistance"),
                          QStringLiteral("curve"), 0.001);
        } else if (fileName_ == QStringLiteral("bindings.json")) {
            form->addRow(new QLabel(QStringLiteral("绑定属性请通过地图右键菜单编辑。"), content));
        } else if (fileName_ == QStringLiteral("zones.json")) {
            addText(form, QStringLiteral("ID"), QStringLiteral("id"));
            addText(form, QStringLiteral("名称"), QStringLiteral("name"));
            addChoice(form, QStringLiteral("类型"), QStringLiteral("type"),
                      {"STORAGE", "PARKING", "CHARGING", "RESTRICTED", "SPEED_LIMIT",
                       "NARROW", "ENTRY", "EXIT", "WORKSPACE", "GENERIC"});
            addJsonValue(form, QStringLiteral("区域成员（含 polygon）"), QStringLiteral("members"),
                         JsonValueEditor::RootKind::Array);
            addStringArray(form, QStringLiteral("用途"), QStringLiteral("subTypes"));
            addJsonValue(form, QStringLiteral("属性"), QStringLiteral("properties"),
                         JsonValueEditor::RootKind::Object);
        } else if (fileName_ == QStringLiteral("landmarks.json")) {
            addText(form, QStringLiteral("ID"), QStringLiteral("id"));
            addText(form, QStringLiteral("名称"), QStringLiteral("name"));
            addText(form, QStringLiteral("类型"), QStringLiteral("type"));
            addText(form, QStringLiteral("节点 ID"), QStringLiteral("nodeId"));
            addText(form, QStringLiteral("区域 ID"), QStringLiteral("zoneId"));
            addOptionalNumber(form, QStringLiteral("高度"), QStringLiteral("height"));
            addOptionalNumber(form, QStringLiteral("角度"), QStringLiteral("theta"));
            addJsonValue(form, QStringLiteral("属性"), QStringLiteral("properties"),
                         JsonValueEditor::RootKind::Object);
        } else if (fileName_ == QStringLiteral("meta.json")) {
            addText(form, QStringLiteral("版本"), QStringLiteral("version"));
            addText(form, QStringLiteral("地图 ID"), QStringLiteral("map_id"));
            addText(form, QStringLiteral("名称"), QStringLiteral("name"));
            addText(form, QStringLiteral("描述"), QStringLiteral("description"));
            addText(form, QStringLiteral("创建者"), QStringLiteral("creator"));
        } else {
            form->addRow(new QLabel(QStringLiteral("选择一条记录以编辑属性。"), content));
        }

        scroll->setWidget(content);
        structuredLayout_->addWidget(scroll);
        applyReadOnlyState();
    }

    void applyReadOnlyState() {
        if (applyButton_) applyButton_->setEnabled(!readOnly_);
        for (QLineEdit* edit : structured_->findChildren<QLineEdit*>()) edit->setReadOnly(readOnly_);
        for (QPlainTextEdit* edit : structured_->findChildren<QPlainTextEdit*>()) edit->setReadOnly(readOnly_);
        for (QAbstractSpinBox* edit : structured_->findChildren<QAbstractSpinBox*>()) edit->setReadOnly(readOnly_);
        for (QComboBox* edit : structured_->findChildren<QComboBox*>()) edit->setEnabled(!readOnly_);
        for (QCheckBox* edit : structured_->findChildren<QCheckBox*>()) edit->setEnabled(!readOnly_);
        for (JsonValueEditor* editor : structured_->findChildren<JsonValueEditor*>())
            editor->setReadOnly(readOnly_);
    }

    bool applyCurrent() {
        if (fileName_.isEmpty() || !callback_) return false;
        writerError_.clear();
        QJsonObject next = object_;
        for (const auto& writer : writers_) writer(&next);
        if (!writerError_.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("属性无效"), writerError_);
            return false;
        }
        return callback_(fileName_, index_, object_, next);
    }

    QTabWidget* tabs_ = nullptr;
    QWidget* structured_ = nullptr;
    QVBoxLayout* structuredLayout_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    bool readOnly_ = false;
    QString fileName_;
    int index_ = -1;
    QJsonObject object_;
    QVector<std::function<void(QJsonObject*)>> writers_;
    QString writerError_;
    ApplyCallback callback_;
    std::function<void()> appliedCallback_;
    QCheckBox* avoidancePresent_ = nullptr;
    QCheckBox* avoidanceEnabled_ = nullptr;
    QVector<QDoubleSpinBox*> avoidanceValues_;
    std::function<void()> avoidancePreviewCallback_;
};

class JsonBatchEdgePropertyEditor : public QWidget {
public:
    using ApplyCallback = std::function<bool(const jsonv2::JsonEdgePatch&)>;

    explicit JsonBatchEdgePropertyEditor(QWidget* parent = nullptr) : QWidget(parent) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        hint_ = new QLabel(QStringLiteral("每个字段默认保持不变；只有选择“设置”或“清空”才会写入所有勾选路径。"), this);
        hint_->setWordWrap(true);
        layout->addWidget(hint_);

        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        auto* content = new QWidget(scroll);
        auto* form = new QFormLayout(content);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

        auto addField = [this, form, content](const QString& label, const QString& key, QWidget* editor,
                                     std::function<QJsonValue()> read,
                                     std::function<void(const QJsonValue&)> load,
                                     bool allowRemove = true) -> QComboBox* {
            auto* row = new QWidget(content);
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            auto* operation = new QComboBox(row);
            operation->addItem(QStringLiteral("未修改"), static_cast<int>(jsonv2::JsonEdgePatchOperation::Keep));
            operation->addItem(QStringLiteral("设置"), static_cast<int>(jsonv2::JsonEdgePatchOperation::Set));
            if (allowRemove)
                operation->addItem(QStringLiteral("清空"), static_cast<int>(jsonv2::JsonEdgePatchOperation::Remove));
            operation->setMinimumWidth(82);
            editor->setEnabled(false);
            connect(operation, QOverload<int>::of(&QComboBox::currentIndexChanged), row,
                    [operation, editor](int) {
                        editor->setEnabled(operation->currentData().toInt() ==
                                           static_cast<int>(jsonv2::JsonEdgePatchOperation::Set));
                    });
            rowLayout->addWidget(operation);
            rowLayout->addWidget(editor, 1);
            form->addRow(label, row);
            Field field;
            field.key = key;
            field.operation = operation;
            field.editor = editor;
            field.read = std::move(read);
            field.load = std::move(load);
            fields_.push_back(std::move(field));
            return operation;
        };

        auto* name = new QLineEdit(content);
        addField(QStringLiteral("名称"), QStringLiteral("name"), name,
                 [name]() { return QJsonValue(name->text()); },
                 [name](const QJsonValue& value) { name->setText(value.toString()); });

        auto* direction = new QComboBox(content);
        direction->addItem(QStringLiteral("ONE（单向通行）"), QStringLiteral("ONE"));
        direction->addItem(QStringLiteral("BOTH（双向通行）"), QStringLiteral("BOTH"));
        addField(QStringLiteral("方向"), QStringLiteral("direction"), direction,
                 [direction]() { return QJsonValue(direction->currentData().toString()); },
                 [direction](const QJsonValue& value) {
                     const int index = direction->findData(value.toString());
                     direction->setCurrentIndex(index >= 0 ? index : 0);
                 }, false);

        auto* types = createEdgeTypeSelector(content, {});
        addField(QStringLiteral("边类型"), QStringLiteral("type"), types,
                 [types]() {
                     QJsonArray values;
                     for (const QString& type : checkedEdgeTypes(types)) values.append(type);
                     return QJsonValue(values);
                 },
                 [types](const QJsonValue& value) {
                     QStringList selected;
                     for (const QJsonValue& item : value.toArray()) selected.push_back(item.toString());
                     for (QCheckBox* box : types->findChildren<QCheckBox*>())
                         box->setChecked(selected.contains(box->property("edgeType").toString()));
                 });

        auto makeNumber = [content](double minimum = 0.0) {
            auto* edit = new QDoubleSpinBox(content);
            edit->setDecimals(6);
            edit->setRange(minimum, 1000000.0);
            return edit;
        };
        auto* maxSpeed = makeNumber();
        addField(QStringLiteral("最大速度"), QStringLiteral("maxSpeed"), maxSpeed,
                 [maxSpeed]() { return QJsonValue(maxSpeed->value()); },
                 [maxSpeed](const QJsonValue& value) { maxSpeed->setValue(value.toDouble()); });

        auto* rotation = new QCheckBox(QStringLiteral("允许旋转"), content);
        addField(QStringLiteral("旋转配置"), QStringLiteral("rotationAllowed"), rotation,
                 [rotation]() { return QJsonValue(rotation->isChecked()); },
                 [rotation](const QJsonValue& value) { rotation->setChecked(value.toBool()); });

        for (const auto& field : {qMakePair(QStringLiteral("最大加速度"), QStringLiteral("maxAcceleration")),
                                  qMakePair(QStringLiteral("最大减速度"), QStringLiteral("maxDeceleration")),
                                  qMakePair(QStringLiteral("最大负载"), QStringLiteral("maxLoad"))}) {
            auto* edit = makeNumber();
            addField(field.first, field.second, edit,
                     [edit]() { return QJsonValue(edit->value()); },
                     [edit](const QJsonValue& value) { edit->setValue(value.toDouble()); });
        }

        auto* vehicles = new QLineEdit(content);
        addField(QStringLiteral("允许车辆（逗号分隔）"), QStringLiteral("allowedVehicles"), vehicles,
                 [vehicles]() {
                     QJsonArray values;
                     for (const QString& value : vehicles->text().split(QLatin1Char(','), QString::SkipEmptyParts))
                         values.append(value.trimmed());
                     return QJsonValue(values);
                 },
                 [vehicles](const QJsonValue& value) {
                     QStringList values;
                     for (const QJsonValue& item : value.toArray()) values.push_back(item.toString());
                     vehicles->setText(values.join(QStringLiteral(", ")));
                 });

        auto* avoidance = new QWidget(content);
        auto* avoidanceLayout = new QGridLayout(avoidance);
        avoidanceLayout->setContentsMargins(0, 0, 0, 0);
        auto* avoidanceEnabled = new QCheckBox(QStringLiteral("启用"), avoidance);
        avoidanceLayout->addWidget(avoidanceEnabled, 0, 0);
        QVector<QDoubleSpinBox*> avoidanceValues;
        const QStringList avoidanceNames{QStringLiteral("左"), QStringLiteral("右"),
                                         QStringLiteral("前"), QStringLiteral("后")};
        // 左/右排在第一行，前/后换行放到它们下方。
        for (int index = 0; index < avoidanceNames.size(); ++index) {
            auto* edit = makeNumber();
            avoidanceValues.push_back(edit);
            const int row = index / 2;
            const int column = (index % 2) * 2 + 1;
            avoidanceLayout->addWidget(new QLabel(avoidanceNames.at(index), avoidance), row, column);
            avoidanceLayout->addWidget(edit, row, column + 1);
        }
        avoidanceOperation_ = addField(
            QStringLiteral("避障配置"), QStringLiteral("avoidance"), avoidance,
            [avoidanceEnabled, avoidanceValues]() {
                return QJsonObject{{QStringLiteral("enabled"), avoidanceEnabled->isChecked()},
                                   {QStringLiteral("left"), avoidanceValues.at(0)->value()},
                                   {QStringLiteral("right"), avoidanceValues.at(1)->value()},
                                   {QStringLiteral("front"), avoidanceValues.at(2)->value()},
                                   {QStringLiteral("rear"), avoidanceValues.at(3)->value()}};
            },
            [avoidanceEnabled, avoidanceValues](const QJsonValue& value) {
                const QJsonObject object = value.toObject();
                avoidanceEnabled->setChecked(object.value(QStringLiteral("enabled")).toBool(true));
                avoidanceValues.at(0)->setValue(object.value(QStringLiteral("left")).toDouble(0.3));
                avoidanceValues.at(1)->setValue(object.value(QStringLiteral("right")).toDouble(0.3));
                avoidanceValues.at(2)->setValue(object.value(QStringLiteral("front")).toDouble(1.0));
                avoidanceValues.at(3)->setValue(object.value(QStringLiteral("rear")).toDouble(0.5));
            });
        avoidanceEnabled_ = avoidanceEnabled;
        avoidanceValues_ = avoidanceValues;
        const auto notifyAvoidance = [this]() {
            if (avoidancePreviewCallback_) avoidancePreviewCallback_();
        };
        connect(avoidanceOperation_, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [notifyAvoidance](int) { notifyAvoidance(); });
        connect(avoidanceEnabled_, &QCheckBox::toggled, this,
                [notifyAvoidance](bool) { notifyAvoidance(); });
        for (QDoubleSpinBox* edit : avoidanceValues_) {
            connect(edit, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                    [notifyAvoidance](double) { notifyAvoidance(); });
        }

        auto* perception = new QWidget(content);
        auto* perceptionLayout = new QFormLayout(perception);
        perceptionLayout->setContentsMargins(0, 0, 0, 0);
        auto* perceptionName = new QComboBox(perception);
        perceptionName->setEditable(false);
        const PerceptionProfileCatalogResult catalog = loadDefaultPerceptionProfileCatalog();
        perceptionName->addItems(catalog.profileIds);
        addCustomProfileAction(perceptionName, this);
        auto* disabledSensors = new QLineEdit(perception);
        perceptionLayout->addRow(QStringLiteral("名称"), perceptionName);
        perceptionLayout->addRow(QStringLiteral("禁用传感器"), disabledSensors);
        addField(QStringLiteral("感知配置"), QStringLiteral("perception"), perception,
                 [perceptionName, disabledSensors]() {
                     QJsonArray sensors;
                     for (const QString& sensor : disabledSensors->text().split(QLatin1Char(','), QString::SkipEmptyParts))
                         sensors.append(sensor.trimmed());
                     return QJsonObject{{QStringLiteral("name"), perceptionName->currentText()},
                                        {QStringLiteral("disabledSensors"), sensors}};
                 },
                 [perceptionName, disabledSensors](const QJsonValue& value) {
                     const QJsonObject object = value.toObject();
                     const QString perceptionNameValue = object.value(QStringLiteral("name")).toString();
                     selectOrAddProfileValue(perceptionName, perceptionNameValue);
                     QStringList sensors;
                     for (const QJsonValue& sensor : object.value(QStringLiteral("disabledSensors")).toArray())
                         sensors.push_back(sensor.toString());
                     disabledSensors->setText(sensors.join(QStringLiteral(", ")));
                 });

        scroll->setWidget(content);
        layout->addWidget(scroll, 1);
        applyButton_ = createChromeButton(QStringLiteral("应用到勾选路径"), this);
        layout->addWidget(applyButton_, 0, Qt::AlignRight);
        connect(applyButton_, &QPushButton::clicked, this, [this]() {
            const jsonv2::JsonEdgePatch patch = edgePatch();
            if (patch.isEmpty()) {
                QMessageBox::information(this, QStringLiteral("未选择修改"),
                                         QStringLiteral("请至少将一个字段设为“设置”或“清空”。"));
                return;
            }
            if (callback_ && callback_(patch) && appliedCallback_) appliedCallback_();
        });
    }

    void setReference(const QJsonObject& object, const QString& label) {
        hint_->setText(QStringLiteral("参考：%1。每个字段默认保持不变；只有选择“设置”或“清空”才会写入所有勾选路径。").arg(label));
        for (const Field& field : fields_) {
            field.operation->setCurrentIndex(0);
            field.load(object.value(field.key));
        }
    }
    void setApplyCallback(ApplyCallback callback) { callback_ = std::move(callback); }
    void setAppliedCallback(std::function<void()> callback) { appliedCallback_ = std::move(callback); }
    void setAvoidancePreviewCallback(std::function<void()> callback) {
        avoidancePreviewCallback_ = std::move(callback);
    }

    // 避障字段在批量编辑中的当前操作（未修改 / 设置 / 清空）。
    jsonv2::JsonEdgePatchOperation avoidanceOperation() const {
        if (!avoidanceOperation_) return jsonv2::JsonEdgePatchOperation::Keep;
        return static_cast<jsonv2::JsonEdgePatchOperation>(
            avoidanceOperation_->currentData().toInt());
    }

    // 对话框中正在编辑的避障参数，仅在 avoidanceOperation() == Set 时有效。
    jsonv2::JsonAvoidance avoidanceDraft() const {
        jsonv2::JsonAvoidance avoidance;
        if (!avoidanceEnabled_ || avoidanceValues_.size() < 4) return avoidance;
        avoidance.enabled = avoidanceEnabled_->isChecked();
        avoidance.left = avoidanceValues_.at(0)->value();
        avoidance.right = avoidanceValues_.at(1)->value();
        avoidance.front = avoidanceValues_.at(2)->value();
        avoidance.rear = avoidanceValues_.at(3)->value();
        return avoidance;
    }

private:
    struct Field {
        QString key;
        QComboBox* operation = nullptr;
        QWidget* editor = nullptr;
        std::function<QJsonValue()> read;
        std::function<void(const QJsonValue&)> load;
    };

    jsonv2::JsonEdgePatch edgePatch() const {
        jsonv2::JsonEdgePatch patch;
        for (const Field& field : fields_) {
            jsonv2::JsonEdgePatchField value;
            value.operation = static_cast<jsonv2::JsonEdgePatchOperation>(
                field.operation->currentData().toInt());
            if (value.operation == jsonv2::JsonEdgePatchOperation::Set)
                value.value = field.read();
            patch.fields.insert(field.key, value);
        }
        return patch;
    }

    QLabel* hint_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    QVector<Field> fields_;
    QComboBox* avoidanceOperation_ = nullptr;
    QCheckBox* avoidanceEnabled_ = nullptr;
    QVector<QDoubleSpinBox*> avoidanceValues_;
    ApplyCallback callback_;
    std::function<void()> appliedCallback_;
    std::function<void()> avoidancePreviewCallback_;
};

class JsonMarkerPublisher : public QObject {
public:
    JsonMarkerPublisher(jsonv2::JsonMapWorkspace* workspace,
                        jsonv2::JsonMapService* service,
                        RvizEmbedWidget* canvas, QObject* parent)
        : QObject(parent), workspace_(workspace), service_(service), canvas_(canvas) {
        ros::NodeHandle privateNodeHandle("~");
        std::string renderMode("batched");
        privateNodeHandle.param("json_marker_render_mode", renderMode, renderMode);
        if (QString::fromStdString(renderMode).trimmed().toLower() ==
            QStringLiteral("legacy")) {
            renderMode_ = jsonv2::JsonMarkerRenderMode::Legacy;
        }
        publisher_ = nodeHandle_.advertise<visualization_msgs::MarkerArray>(
            "/forklift_nav_editor/json/map_markers", 1, true);
        overlayPublisher_ = nodeHandle_.advertise<visualization_msgs::MarkerArray>(
            "/forklift_nav_editor/json/overlay_markers", 1, false);
        zoneHighlightPublisher_ = nodeHandle_.advertise<visualization_msgs::MarkerArray>(
            "/forklift_nav_deploy/json/zone_highlight_markers", 1, false);
        curvePreviewPublisher_ = nodeHandle_.advertise<visualization_msgs::MarkerArray>(
            "/curve_preview_markers", 1, false);
        selectionRectTimer_ = new QTimer(this);
        selectionRectTimer_->setSingleShot(true);
        selectionRectTimer_->setInterval(33);
        connect(selectionRectTimer_, &QTimer::timeout,
                this, [this]() { publishOverlay(); });
        zoneHighlightTimer_ = new QTimer(this);
        zoneHighlightTimer_->setSingleShot(true);
        zoneHighlightTimer_->setInterval(33);
        connect(zoneHighlightTimer_, &QTimer::timeout,
                this, [this]() { publishZoneHighlight(); });
        previewTimer_ = new QTimer(this);
        previewTimer_->setSingleShot(true);
        previewTimer_->setInterval(50);
        connect(previewTimer_, &QTimer::timeout, this, [this]() {
            if (mapPublishPending_) {
                publishMap();
                pendingNodeIds_.clear();
            } else if (!pendingNodeIds_.isEmpty()) {
                publishNodeDelta();
                pendingNodeIds_.clear();
            }
            if (curvePublishPending_) publishCurvePreview();
            mapPublishPending_ = false;
            curvePublishPending_ = false;
        });
        connect(workspace_, &jsonv2::JsonMapWorkspace::changed,
                this, [this]() {
                    hasPreview_ = false;
                    requestMapPublish();
                    requestOverlayPublish();
                });
        connect(service_, &jsonv2::JsonMapService::previewDocumentChanged,
                this, [this]() {
                    hasPreview_ = true;
                    if (overlay_.activeCurveEdge >= 0) requestCurvePublish();
                    else requestMapPublish();
                    requestOverlayPublish();
                });
        connect(service_, &jsonv2::JsonMapService::previewNodesChanged,
                this, [this](const QStringList& nodeIds) {
                    hasPreview_ = true;
                    for (const QString& nodeId : nodeIds) pendingNodeIds_.insert(nodeId);
                    if (!previewTimer_->isActive()) previewTimer_->start();
                    requestOverlayPublish();
                });
        connect(service_, &jsonv2::JsonMapService::previewEdgeChanged,
                this, [this](int edgeIndex) {
                    hasPreview_ = true;
                    if (edgeIndex == overlay_.activeCurveEdge) requestCurvePublish();
                    else requestMapPublish();
                });
    }

    void setFloor(int floor) {
        if (floor_ == floor) return;
        floor_ = floor;
        requestMapPublish();
        requestCurvePublish();
        requestOverlayPublish();
    }

    void setSelectedNodes(const QStringList& nodeIds) {
        if (overlay_.selectedNodeIds == nodeIds) return;
        overlay_.selectedNodeIds = nodeIds;
        requestOverlayPublish();
    }

    void setGroupRotateCenter(const QPointF& center) {
        if (!kShowGroupRotateCenterMarker) {
            // 开关关闭时不绘制选区中心的橙黄色点，同时清除可能残留的旧标记
            clearGroupRotateCenter();
            return;
        }
        if (overlay_.groupRotateCenterVisible && overlay_.groupRotateCenter == center) return;
        overlay_.groupRotateCenterVisible = true;
        overlay_.groupRotateCenter = center;
        requestOverlayPublish();
    }

    void clearGroupRotateCenter() {
        if (!overlay_.groupRotateCenterVisible) return;
        overlay_.groupRotateCenterVisible = false;
        overlay_.groupRotateCenter = QPointF();
        requestOverlayPublish();
    }

    void setGroupRotateOrigin(const QVector<jsonv2::JsonPoint>& positions,
                              const QVector<jsonv2::JsonQuaternion>& quaternions,
                              const QVector<jsonv2::JsonPoint>& pathStarts,
                              const QVector<jsonv2::JsonPoint>& pathEnds) {
        overlay_.groupRotateOriginPositions = positions;
        overlay_.groupRotateOriginQuaternions = quaternions;
        overlay_.groupRotateOriginPathStarts = pathStarts;
        overlay_.groupRotateOriginPathEnds = pathEnds;
        requestOverlayPublish();
    }

    void clearGroupRotateOrigin() {
        if (overlay_.groupRotateOriginPositions.isEmpty() &&
            overlay_.groupRotateOriginQuaternions.isEmpty() &&
            overlay_.groupRotateOriginPathStarts.isEmpty() &&
            overlay_.groupRotateOriginPathEnds.isEmpty()) return;
        overlay_.groupRotateOriginPositions.clear();
        overlay_.groupRotateOriginQuaternions.clear();
        overlay_.groupRotateOriginPathStarts.clear();
        overlay_.groupRotateOriginPathEnds.clear();
        requestOverlayPublish();
    }

    void setActiveCurveEdge(int index, int synchronizedReverseEdge = -1) {
        if (overlay_.activeCurveEdge == index &&
            overlay_.synchronizedReverseEdge == synchronizedReverseEdge) return;
        overlay_.activeCurveEdge = index;
        overlay_.synchronizedReverseEdge = synchronizedReverseEdge;
        requestMapPublish();
        requestCurvePublish();
    }

    void setCurveHiddenNodes(const QStringList& nodeIds) {
        if (overlay_.hiddenNodeIds == nodeIds) return;
        overlay_.hiddenNodeIds = nodeIds;
        requestMapPublish();
    }

    void setVirtualPath(const QString& from = QString(), const QString& to = QString(),
                        const QString& direction = QStringLiteral("ONE")) {
        if (overlay_.virtualNodeIds.isEmpty() && overlay_.virtualFrom == from &&
            overlay_.virtualTo == to && overlay_.virtualDirection == direction) return;
        overlay_.virtualNodeIds.clear();
        overlay_.virtualFrom = from;
        overlay_.virtualTo = to;
        overlay_.virtualDirection = direction;
        requestOverlayPublish();
    }

    void setVirtualPaths(const QStringList& nodeIds,
                         const QString& direction = QStringLiteral("ONE")) {
        if (overlay_.virtualFrom.isEmpty() && overlay_.virtualTo.isEmpty() &&
            overlay_.virtualNodeIds == nodeIds && overlay_.virtualDirection == direction) return;
        overlay_.virtualFrom.clear();
        overlay_.virtualTo.clear();
        overlay_.virtualNodeIds = nodeIds;
        overlay_.virtualDirection = direction;
        requestOverlayPublish();
    }

    void setBatchPreview(const QVector<jsonv2::JsonPoint>& positions = {},
                         const QVector<jsonv2::JsonQuaternion>& quaternions = {}) {
        overlay_.batchPreviewPositions = positions;
        overlay_.batchPreviewQuaternions = quaternions;
        requestOverlayPublish();
    }

    void setApproachPreview(const QVector<QVector<jsonv2::JsonPoint>>& paths = {},
                            int floor = std::numeric_limits<int>::min()) {
        overlay_.approachPreviewPaths = paths;
        overlay_.approachPreviewFloor = floor;
        requestOverlayPublish();
    }

    void setZoneHighlight(const QVector<jsonv2::JsonPoint>& positions, bool visible,
                          const QColor& color, float alpha, double radius) {
        zoneHighlightPositions_ = visible ? positions : QVector<jsonv2::JsonPoint>();
        zoneHighlightColor_ = color;
        zoneHighlightAlpha_ = alpha;
        zoneHighlightRadius_ = radius;
        requestZoneHighlightPublish();
    }

    void setAvoidancePreview(
        const QVector<QString>& edgeIds = {},
        const QMap<QString, jsonv2::JsonAvoidance>& overrides =
            QMap<QString, jsonv2::JsonAvoidance>()) {
        if (!avoidancePreviewEnabled_) return;
        overlay_.avoidancePreviewEdgeIds = edgeIds;
        overlay_.avoidancePreviewOverrides = overrides;
        requestOverlayPublish();
    }

    // 开关关闭时彻底清空预览，打开后由调用方重新计算要显示的路径。
    void setAvoidancePreviewEnabled(bool enabled) {
        avoidancePreviewEnabled_ = enabled;
        overlay_.avoidancePreviewEdgeIds.clear();
        overlay_.avoidancePreviewOverrides.clear();
        requestOverlayPublish();
    }

    bool avoidancePreviewEnabled() const { return avoidancePreviewEnabled_; }

    void clear() {
        selectionRectTimer_->stop();
        zoneHighlightTimer_->stop();
        previewTimer_->stop();
        mapPublishPending_ = false;
        curvePublishPending_ = false;
        pendingNodeIds_.clear();
        overlay_.hiddenNodeIds.clear();
        overlay_.batchPreviewPositions.clear();
        overlay_.batchPreviewQuaternions.clear();
        overlay_.approachPreviewPaths.clear();
        overlay_.approachPreviewFloor = std::numeric_limits<int>::min();
        overlay_.avoidancePreviewEdgeIds.clear();
        overlay_.avoidancePreviewOverrides.clear();
        overlay_.groupRotateOriginPositions.clear();
        overlay_.groupRotateOriginQuaternions.clear();
        overlay_.groupRotateOriginPathStarts.clear();
        overlay_.groupRotateOriginPathEnds.clear();
        zoneHighlightPositions_.clear();
        visualization_msgs::MarkerArray array;
        visualization_msgs::Marker marker;
        marker.header.frame_id = "map";
        marker.header.stamp = ros::Time::now();
        marker.ns = "json_v2_editor";
        marker.action = visualization_msgs::Marker::DELETEALL;
        array.markers.push_back(marker);
        publisher_.publish(array);
        overlayPublisher_.publish(array);
        zoneHighlightPublisher_.publish(jsonv2::buildZoneHighlightMarkers(
            {}, ros::Time::now(), 1.0f, 0.0f, 0.0f, 0.0f, 0.1));
        curvePreviewPublisher_.publish(jsonv2::buildCurvePreviewMarkers(
            jsonv2::JsonMapDocument(), floor_, -1, ros::Time::now()));
    }

    void publish() {
        previewTimer_->stop();
        selectionRectTimer_->stop();
        mapPublishPending_ = false;
        curvePublishPending_ = false;
        pendingNodeIds_.clear();
        publishMap();
        publishCurvePreview();
        publishOverlay();
        publishZoneHighlight();
    }

private:
    const jsonv2::JsonMapDocument& currentDocument() const {
        return hasPreview_ ? service_->document() : workspace_->document();
    }

    void requestMapPublish() {
        mapPublishPending_ = true;
        pendingNodeIds_.clear();
        if (!previewTimer_->isActive()) previewTimer_->start();
    }

    void requestCurvePublish() {
        curvePublishPending_ = true;
        if (!previewTimer_->isActive()) previewTimer_->start();
    }

    void requestOverlayPublish() {
        if (!selectionRectTimer_->isActive()) selectionRectTimer_->start();
    }

    void requestZoneHighlightPublish() {
        if (zoneHighlightTimer_ && !zoneHighlightTimer_->isActive())
            zoneHighlightTimer_->start();
    }

    void publishMap() {
        jsonv2::JsonRenderOverlay staticOverlay;
        staticOverlay.hiddenNodeIds = overlay_.hiddenNodeIds;
        staticOverlay.activeCurveEdge = overlay_.activeCurveEdge;
        staticOverlay.synchronizedReverseEdge = overlay_.synchronizedReverseEdge;
        publisher_.publish(jsonv2::buildEditorMarkers(
            currentDocument(), floor_, ros::Time::now(), staticOverlay, renderMode_));
        wakeCanvas();
    }

    void publishCurvePreview() {
        curvePreviewPublisher_.publish(jsonv2::buildCurvePreviewMarkers(
            currentDocument(), floor_, overlay_.activeCurveEdge, ros::Time::now(),
            overlay_.synchronizedReverseEdge >= 0));
        wakeCanvas();
    }

    void publishNodeDelta() {
        jsonv2::JsonRenderOverlay staticOverlay;
        staticOverlay.hiddenNodeIds = overlay_.hiddenNodeIds;
        staticOverlay.activeCurveEdge = overlay_.activeCurveEdge;
        staticOverlay.synchronizedReverseEdge = overlay_.synchronizedReverseEdge;
        QStringList nodeIds;
        nodeIds.reserve(pendingNodeIds_.size());
        for (const QString& nodeId : pendingNodeIds_) nodeIds.push_back(nodeId);
        publisher_.publish(jsonv2::buildEditorNodeDeltaMarkers(
            currentDocument(), floor_, ros::Time::now(), nodeIds,
            staticOverlay, renderMode_));
        wakeCanvas();
    }

    void publishOverlay() {
        overlayPublisher_.publish(jsonv2::buildEditorOverlayMarkers(
            currentDocument(), floor_, ros::Time::now(), overlay_));
        wakeCanvas();
    }

    void publishZoneHighlight() {
        zoneHighlightPublisher_.publish(jsonv2::buildZoneHighlightMarkers(
            zoneHighlightPositions_, ros::Time::now(),
            zoneHighlightColor_.redF(), zoneHighlightColor_.greenF(),
            zoneHighlightColor_.blueF(), zoneHighlightAlpha_, zoneHighlightRadius_));
        wakeCanvas();
    }

    void wakeCanvas() {
        if (canvas_) canvas_->forceRefresh();
    }

    jsonv2::JsonMapWorkspace* workspace_ = nullptr;
    jsonv2::JsonMapService* service_ = nullptr;
    RvizEmbedWidget* canvas_ = nullptr;
    ros::NodeHandle nodeHandle_;
    ros::Publisher publisher_;
    ros::Publisher overlayPublisher_;
    ros::Publisher zoneHighlightPublisher_;
    ros::Publisher curvePreviewPublisher_;
    int floor_ = 1;
    jsonv2::JsonRenderOverlay overlay_;
    QTimer* selectionRectTimer_ = nullptr;
    QTimer* zoneHighlightTimer_ = nullptr;
    QTimer* previewTimer_ = nullptr;
    bool hasPreview_ = false;
    bool mapPublishPending_ = false;
    bool curvePublishPending_ = false;
    QSet<QString> pendingNodeIds_;
    QVector<jsonv2::JsonPoint> zoneHighlightPositions_;
    QColor zoneHighlightColor_{QStringLiteral("#ff0000")};
    float zoneHighlightAlpha_ = 0.4f;
    double zoneHighlightRadius_ = 0.192;
    jsonv2::JsonMarkerRenderMode renderMode_ = jsonv2::JsonMarkerRenderMode::Batched;
    // 与「避障范围显示」开关默认关闭保持一致；宿主页创建时会再显式下发一次。
    bool avoidancePreviewEnabled_ = false;
};

JsonEditorWidget::JsonEditorWidget(const QString& initialDirectory, QWidget* parent)
    : QWidget(parent), workspace_(this), service_(&workspace_), lastDirectory_(initialDirectory) {
    setObjectName(QStringLiteral("JsonEditorWidget"));
    setStyleSheet(QStringLiteral(
        "#JsonEditorWidget { background: #303030; color: #eeeeee; }"
        "QTableWidget, QPlainTextEdit, QListWidget { background: #242628; color: #eeeeee; gridline-color: #4b5054; }"
        "QHeaderView::section { background: #353a3d; color: #eeeeee; padding: 5px; border: 0; }"
        "QTabBar::tab { background: #34383b; color: #dddddd; padding: 7px 12px; }"
        "QTabBar::tab:selected { background: #53616a; color: white; }"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    canvasRoot_ = new QWidget(this);
    root->addWidget(canvasRoot_, 1);
    canvas_ = new RvizEmbedWidget(canvasRoot_, QStringLiteral("config/editor_view.rviz"),
                                  QStringLiteral("/forklift_nav_editor/json/map_markers"),
                                  TfDisplayMode::BaseLinkOnly);
    canvas_->setDisplayOnly(false);
    canvas_->setEditModeActive(true);
    canvas_->setProperty("jsonFloor", 1);
    markerPublisher_ = new JsonMarkerPublisher(&workspace_, &service_, canvas_, this);
    rulerHandler_ = new RulerMeasureHandler(this);
    rulerHandler_->setRvizWidget(canvas_);
    pointCloudController_ = new EditorPointCloudController(this);
    vehiclePoseProvider_ = new JsonVehiclePoseProvider();

    // TXT 与 JSON 各持有一个布局管理器实例，但实例化完全相同的可视外壳。
    layoutManager_ = new EditorLayoutManager(this);
    layoutManager_->initialize(canvasRoot_, canvas_, EditorLayoutManager::LayoutParams(),
                               EditorLayoutManager::Profile::JsonV2);
    floorCombo_ = layoutManager_->floorCombo();
    viewCombo_ = layoutManager_->viewCombo();
    connect(layoutManager_, &EditorLayoutManager::vehicleModelChanged, this,
            [this](const QString& path) { canvas_->setVehicleModelFile(path); });
    connect(layoutManager_, &EditorLayoutManager::vehicleModelTransformChanged, this,
            [this](const VehicleModelTransform& transform) {
              applyVehicleModelTransform(*canvas_, transform);
            });
    if (layoutManager_->modelCombo()) {
      applyVehicleModelTransform(*canvas_, layoutManager_->modelCombo()->modelTransform());
      canvas_->setVehicleModelFile(layoutManager_->modelCombo()->currentModelFile());
    }

    transformCommitTimer_ = new QTimer(this);
    transformCommitTimer_->setSingleShot(true);
    transformCommitTimer_->setInterval(80);
    connect(transformCommitTimer_, &QTimer::timeout,
            this, &JsonEditorWidget::commitPendingNodeTransform);

    // 框选整体旋转面板（右上角浮层）
    groupRotatePanel_ = new QFrame(canvasRoot_);
    groupRotatePanel_->setObjectName(QStringLiteral("jsonGroupRotatePanel"));
    groupRotatePanel_->setStyleSheet(QStringLiteral(
        "QFrame#jsonGroupRotatePanel { background: rgba(48, 48, 48, 0.98); "
        "border: 1px solid #666666; border-radius: 6px; }"
        "QLabel { color: #e0e0e0; font-size: 12px; }"
        "QDoubleSpinBox { color: white; background: #383838; border: 1px solid #555; "
        "border-radius: 3px; padding: 3px 6px; font-size: 12px; min-height: 22px; }"
        "QPushButton { color: white; background: #404040; border: 1px solid #666; "
        "border-radius: 3px; padding: 5px 10px; font-size: 12px; min-height: 26px; }"
        "QPushButton:hover { background: #505050; }"
        "QPushButton:pressed { background: #303030; }"
        "QPushButton:disabled { color: #888888; background: #333333; }"));
    auto* rotatePanelLayout = new QVBoxLayout(groupRotatePanel_);
    rotatePanelLayout->setContentsMargins(10, 8, 10, 8);
    rotatePanelLayout->setSpacing(6);

    groupRotateCenterLabel_ = new QLabel(QStringLiteral("中心 (—, —)"), groupRotatePanel_);
    rotatePanelLayout->addWidget(groupRotateCenterLabel_);

    auto* rotateRow = new QHBoxLayout();
    rotateRow->setSpacing(6);
    groupRotateBtn_ = createChromeButton(QStringLiteral("整体旋转"), groupRotatePanel_);
    groupRotateAngleEdit_ = new QDoubleSpinBox(groupRotatePanel_);
    // 允许任意角度（含负值、>360°），与方案约定一致；旋转以 360° 为周期
    groupRotateAngleEdit_->setRange(-3600.0, 3600.0);
    groupRotateAngleEdit_->setSingleStep(1.0);
    groupRotateAngleEdit_->setDecimals(1);
    groupRotateAngleEdit_->setSuffix(QStringLiteral("°"));
    groupRotateAngleEdit_->setValue(0.0);
    groupRotateApplyBtn_ = createChromeButton(QStringLiteral("应用"), groupRotatePanel_);
    groupRotateCancelBtn_ = createChromeButton(QStringLiteral("重置"), groupRotatePanel_);
    // 应用/重置按钮放在角度设置的同一行右侧
    rotateRow->addWidget(groupRotateBtn_);
    rotateRow->addWidget(groupRotateAngleEdit_);
    rotateRow->addWidget(groupRotateApplyBtn_);
    rotateRow->addWidget(groupRotateCancelBtn_);
    rotateRow->addStretch();
    rotatePanelLayout->addLayout(rotateRow);

    groupRotateBtn_->setEnabled(false);
    groupRotateApplyBtn_->setEnabled(false);
    groupRotateCancelBtn_->setEnabled(false);
    groupRotatePanel_->hide();

    groupRotatePreviewTimer_ = new QTimer(this);
    groupRotatePreviewTimer_->setSingleShot(true);
    groupRotatePreviewTimer_->setInterval(80);
    connect(groupRotatePreviewTimer_, &QTimer::timeout,
            this, &JsonEditorWidget::applyGroupRotatePreview);
    connect(groupRotateBtn_, &QPushButton::clicked,
            this, &JsonEditorWidget::beginGroupRotate);
    connect(groupRotateAngleEdit_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, [this](double) {
                if (!groupRotateActive_) return;
                if (groupRotatePreviewTimer_) groupRotatePreviewTimer_->start();
            });
    // 输入完成（回车或焦点离开）后，把键盘焦点还给画布，
    // 使方向键/旋转键/升降键等快捷键能立即衔接使用，不再停留在角度输入框。
    connect(groupRotateAngleEdit_, &QDoubleSpinBox::editingFinished,
            this, [this]() {
                if (groupRotatePreviewTimer_) groupRotatePreviewTimer_->start();
                if (canvas_) canvas_->focusRenderPanel();
            });
    connect(groupRotateApplyBtn_, &QPushButton::clicked,
            this, &JsonEditorWidget::commitGroupRotate);
    connect(groupRotateCancelBtn_, &QPushButton::clicked,
            this, &JsonEditorWidget::cancelGroupRotate);

    auto* draggableCurvePanel = new DraggableCurvePanel(canvasRoot_);
    curvePanel_ = draggableCurvePanel;
    curvePanel_->setObjectName(QStringLiteral("jsonCurvePanel"));
    curvePanel_->setFixedWidth(290);
    curvePanel_->setStyleSheet(QStringLiteral(
        "QFrame#jsonCurvePanel { background: rgba(48, 48, 48, 0.98); "
        "border: 1px solid #666666; border-radius: 6px; }"
        "QLabel#title { color: #ffffff; font-weight: bold; font-size: 14px; }"
        "QLabel { color: #e0e0e0; font-size: 12px; }"
        "QComboBox, QDoubleSpinBox { color: white; background: #383838; "
        "border: 1px solid #555; border-radius: 3px; padding: 3px 6px; "
        "font-size: 12px; min-height: 22px; }"
        "QPushButton { color: white; background: #404040; border: 1px solid #666; "
        "border-radius: 3px; padding: 5px 10px; font-size: 12px; min-height: 26px; }"
        "QPushButton:hover { background: #505050; }"
        "QPushButton:pressed { background: #303030; }"
        "QPushButton#confirmBtn { background: #4a90d9; border-color: #3a7bc8; }"
        "QPushButton#confirmBtn:hover { background: #5a9ee8; }"
        "QPushButton#cancelBtn { background: #505050; }"
        "QGroupBox { color: #cccccc; font-size: 12px; border: 1px solid #555; "
        "border-radius: 4px; margin-top: 8px; padding-top: 8px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 3px; }"));
    auto* curveLayout = new QVBoxLayout(curvePanel_);
    curveLayout->setContentsMargins(0, 0, 0, 0);
    curveLayout->setSpacing(0);

    auto* curveTitleBar = new QWidget(curvePanel_);
    curveTitleBar->setFixedHeight(40);
    curveTitleBar->setCursor(Qt::SizeAllCursor);
    auto* curveTitleLayout = new QHBoxLayout(curveTitleBar);
    curveTitleLayout->setContentsMargins(12, 0, 12, 0);
    auto* curveTitleIcon = new QLabel(QStringLiteral("〰"), curveTitleBar);
    curveTitleIcon->setAttribute(Qt::WA_TransparentForMouseEvents);
    curveTitleIcon->setStyleSheet(QStringLiteral("color: #4a90d9; font-size: 16px;"));
    curveTitleLayout->addWidget(curveTitleIcon);
    auto* curveTitle = new QLabel(QStringLiteral("曲线路径编辑"), curveTitleBar);
    curveTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
    curveTitle->setObjectName(QStringLiteral("title"));
    curveTitleLayout->addWidget(curveTitle);
    auto* curveDragHint = new QLabel(QStringLiteral("拖动移动面板"), curveTitleBar);
    curveDragHint->setAttribute(Qt::WA_TransparentForMouseEvents);
    curveDragHint->setStyleSheet(QStringLiteral("color: #888888; font-size: 10px;"));
    curveTitleLayout->addWidget(curveDragHint, 0, Qt::AlignRight);
    curveLayout->addWidget(curveTitleBar);
    draggableCurvePanel->setDragHandle(curveTitleBar);

    auto* curveContent = new QWidget(curvePanel_);
    auto* curveContentLayout = new QVBoxLayout(curveContent);
    curveContentLayout->setContentsMargins(15, 15, 15, 15);
    curveContentLayout->setSpacing(10);

    auto* stationGroup = new QGroupBox(QStringLiteral("站点选择"), curveContent);
    auto* stationLayout = new QGridLayout(stationGroup);
    curveFromCombo_ = new QComboBox(curvePanel_);
    curveToCombo_ = new QComboBox(curvePanel_);
    curveDirectionCombo_ = new QComboBox(stationGroup);
    curveDirectionCombo_->addItem(QStringLiteral("双向"), QStringLiteral("BOTH"));
    curveDirectionCombo_->addItem(QStringLiteral("单向"), QStringLiteral("ONE"));
    curveDirectionCombo_->setToolTip(QStringLiteral("单向按起点到终点通行"));
    const QString stationSelectorStyle = QStringLiteral(
        "QComboBox { color: #f5f7fa; background-color: #30353b; "
        "border: 1px solid #69727d; border-radius: 3px; padding: 3px 24px 3px 7px; }"
        "QComboBox:hover { border-color: #8b98a5; }"
        "QComboBox:focus { border-color: #4a90d9; }"
        "QComboBox:disabled { color: #9aa4af; background-color: #252a30; }"
        "QComboBox::drop-down { background-color: #444b53; border: none; width: 20px; }"
        "QComboBox::drop-down:hover { background-color: #56616d; }");
    const QString stationPopupStyle = QStringLiteral(
        "QListView { color: #f5f7fa; background-color: #30353b; "
        "border: 1px solid #69727d; outline: 0; }"
        "QListView::item { color: #f5f7fa; min-height: 24px; padding: 2px 7px; }"
        "QListView::item:hover { color: #ffffff; background-color: #444f5b; }"
        "QListView::item:selected { color: #ffffff; background-color: #4a90d9; }");
    const auto configureStationSelector = [&stationSelectorStyle, &stationPopupStyle](QComboBox* selector) {
        selector->setStyleSheet(stationSelectorStyle);
        QPalette selectorPalette = selector->palette();
        selectorPalette.setColor(QPalette::Text, QColor(QStringLiteral("#f5f7fa")));
        selectorPalette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#f5f7fa")));
        selectorPalette.setColor(QPalette::Base, QColor(QStringLiteral("#30353b")));
        selectorPalette.setColor(QPalette::Button, QColor(QStringLiteral("#30353b")));
        selectorPalette.setColor(QPalette::Highlight, QColor(QStringLiteral("#4a90d9")));
        selectorPalette.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
        selector->setPalette(selectorPalette);

        auto* popup = new QListView(selector);
        popup->setStyleSheet(stationPopupStyle);
        popup->setUniformItemSizes(true);
        popup->setFrameShape(QFrame::NoFrame);
        QPalette popupPalette = popup->palette();
        popupPalette.setColor(QPalette::Text, QColor(QStringLiteral("#f5f7fa")));
        popupPalette.setColor(QPalette::Base, QColor(QStringLiteral("#30353b")));
        popupPalette.setColor(QPalette::Highlight, QColor(QStringLiteral("#4a90d9")));
        popupPalette.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
        popup->setPalette(popupPalette);
        selector->setView(popup);
    };
    configureStationSelector(curveFromCombo_);
    configureStationSelector(curveToCombo_);
    configureStationSelector(curveDirectionCombo_);
    curveFromCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    curveToCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    curveFromCombo_->setMinimumContentsLength(12);
    curveToCombo_->setMinimumContentsLength(12);
    stationLayout->addWidget(new QLabel(QStringLiteral("起点站点ID:"), stationGroup), 0, 0);
    stationLayout->addWidget(curveFromCombo_, 0, 1);
    stationLayout->addWidget(new QLabel(QStringLiteral("终点站点ID:"), stationGroup), 1, 0);
    stationLayout->addWidget(curveToCombo_, 1, 1);
    stationLayout->addWidget(new QLabel(QStringLiteral("通行方向"), stationGroup), 2, 0);
    stationLayout->addWidget(curveDirectionCombo_, 2, 1);
    stationLayout->setColumnStretch(1, 1);
    curveContentLayout->addWidget(stationGroup);

    auto* controlGroup = new QGroupBox(QStringLiteral("控制点 (Ctrl+左键拖拽)"), curveContent);
    auto* controlLayout = new QGridLayout(controlGroup);
    auto createCoordinate = [this]() {
        auto* spin = new QDoubleSpinBox(curvePanel_);
        spin->setRange(-100000.0, 100000.0);
        spin->setDecimals(3);
        spin->setSingleStep(0.1);
        spin->setKeyboardTracking(false);
        return spin;
    };
    curveCp1X_ = createCoordinate();
    curveCp1Y_ = createCoordinate();
    curveCp2X_ = createCoordinate();
    curveCp2Y_ = createCoordinate();
    controlLayout->addWidget(new QLabel(QStringLiteral("控制点 1"), curvePanel_), 0, 0);
    controlLayout->addWidget(new QLabel(QStringLiteral("X"), curvePanel_), 0, 1);
    controlLayout->addWidget(curveCp1X_, 0, 2);
    controlLayout->addWidget(new QLabel(QStringLiteral("Y"), curvePanel_), 0, 3);
    controlLayout->addWidget(curveCp1Y_, 0, 4);
    controlLayout->addWidget(new QLabel(QStringLiteral("控制点 2"), curvePanel_), 1, 0);
    controlLayout->addWidget(new QLabel(QStringLiteral("X"), curvePanel_), 1, 1);
    controlLayout->addWidget(curveCp2X_, 1, 2);
    controlLayout->addWidget(new QLabel(QStringLiteral("Y"), curvePanel_), 1, 3);
    controlLayout->addWidget(curveCp2Y_, 1, 4);
    auto* resetCurve = new QPushButton(QStringLiteral("重置控制点"), controlGroup);
    resetCurve->setToolTip(QStringLiteral("恢复默认控制点位置"));
    auto* optimizeCurve = new QPushButton(QStringLiteral("一键优化"), controlGroup);
    optimizeCurve->setToolTip(QStringLiteral("基于相邻路径方向计算控制点"));
    optimizeCurve->setStyleSheet(QStringLiteral(
        "background-color: #2ecc71; color: white; font-weight: bold;"));
    controlLayout->addWidget(resetCurve, 2, 0, 1, 5);
    controlLayout->addWidget(optimizeCurve, 3, 0, 1, 5);
    curveContentLayout->addWidget(controlGroup);

    auto* advancedGroup = new QGroupBox(QStringLiteral("高级参数"), curveContent);
    auto* advancedLayout = new QHBoxLayout(advancedGroup);
    curveSampleDistance_ = new QDoubleSpinBox(curvePanel_);
    curveSampleDistance_->setRange(0.1, 10.0);
    curveSampleDistance_->setDecimals(2);
    curveSampleDistance_->setSingleStep(0.1);
    curveSampleDistance_->setValue(jsonv2::JsonCurve().sampleDistance);
    curveSampleDistance_->setKeyboardTracking(false);
    advancedLayout->addWidget(new QLabel(QStringLiteral("曲线采样间距 (m):"), advancedGroup));
    advancedLayout->addWidget(curveSampleDistance_);
    curveContentLayout->addWidget(advancedGroup);

    curveSyncReverse_ = new QCheckBox(QStringLiteral("同时更新反向路径的曲线"), curveContent);
    curveSyncReverse_->setStyleSheet(QStringLiteral("color: #e0e0e0;"));
    curveSyncReverse_->hide();
    curveContentLayout->addWidget(curveSyncReverse_);

    auto* infoGroup = new QGroupBox(QStringLiteral("曲线信息"), curveContent);
    auto* infoLayout = new QHBoxLayout(infoGroup);
    curveSampleCountLabel_ = new QLabel(QStringLiteral("预览采样点数: --"), infoGroup);
    curveLengthLabel_ = new QLabel(QStringLiteral("曲线长度: -- m"), infoGroup);
    infoLayout->addWidget(curveSampleCountLabel_);
    infoLayout->addWidget(curveLengthLabel_);
    curveContentLayout->addWidget(infoGroup);

    auto* curveButtons = new QHBoxLayout();
    curveConfirmBtn_ = new QPushButton(QStringLiteral("添加曲线"), curvePanel_);
    auto* cancelCurve = new QPushButton(QStringLiteral("取消"), curvePanel_);
    curveConfirmBtn_->setObjectName(QStringLiteral("confirmBtn"));
    cancelCurve->setObjectName(QStringLiteral("cancelBtn"));
    curveButtons->addWidget(curveConfirmBtn_);
    curveButtons->addWidget(cancelCurve);
    curveLayout->addLayout(curveButtons);

    auto* curveTip = new QLabel(
        QStringLiteral("提示: 在RViz中按Ctrl+左键拖拽控制点调整曲线"),
        curveContent);
    curveTip->setWordWrap(true);
    curveTip->setAlignment(Qt::AlignCenter);
    curveTip->setStyleSheet(QStringLiteral(
        "color: #888888; font-size: 10px; background: #383838; "
        "border-radius: 4px; padding: 8px;"));
    curveContentLayout->addWidget(curveTip);
    curveLayout->addWidget(curveContent);

    auto endpointChanged = [this](int) {
        if (curvePanelUpdating_) return;
        const QString fromId = curveFromCombo_->currentData().toString();
        const QString toId = curveToCombo_->currentData().toString();
        if (fromId.isEmpty() || toId.isEmpty() || fromId == toId) return;
        // 端点改动后按最终端点重新定位：命中已有边则继续编辑它，否则进入新建。
        markerPublisher_->setCurveHiddenNodes(QStringList());
        applyCurveEditorTarget(fromId, toId, QStringList{fromId, toId});
        updateCurveEditorPreview(false);
    };
    connect(curveFromCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, endpointChanged);
    connect(curveToCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, endpointChanged);
    connect(curveDirectionCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateCurveEditorPreview(false); });
    connect(curveSyncReverse_, &QCheckBox::toggled,
            this, [this](bool) { updateCurveEditorPreview(false); });
    for (QDoubleSpinBox* spin : {curveCp1X_, curveCp1Y_, curveCp2X_, curveCp2Y_,
                                 curveSampleDistance_}) {
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this, [this](double) { updateCurveEditorPreview(false); });
    }
    connect(resetCurve, &QPushButton::clicked,
            this, [this]() { updateCurveEditorPreview(true); });
    connect(optimizeCurve, &QPushButton::clicked,
            this, &JsonEditorWidget::optimizeCurveEditorControls);
    connect(curveConfirmBtn_, &QPushButton::clicked,
            this, &JsonEditorWidget::commitCurveEditor);
    connect(cancelCurve, &QPushButton::clicked,
            this, &JsonEditorWidget::cancelCurveEditor);
    curvePanel_->hide();

    connect(workspace_.undoStack(), &QUndoStack::indexChanged,
            this, &JsonEditorWidget::onJsonUndoIndexChanged);

    connect(layoutManager_, &EditorLayoutManager::exitEditClicked,
            this, [this]() { emit exitEditRequested(); });
    connect(layoutManager_, &EditorLayoutManager::importMapClicked,
            this, &JsonEditorWidget::openDirectory);
    connect(layoutManager_, &EditorLayoutManager::toolStationToggled,
            this, &JsonEditorWidget::showAddNodeMenu);
    connect(layoutManager_, &EditorLayoutManager::toolRouteClicked,
            this, [this]() { showAddEdgeDialog(false); });
    connect(layoutManager_, &EditorLayoutManager::toolCurvePathClicked,
            this, &JsonEditorWidget::showCurveEditor);
    connect(layoutManager_, &EditorLayoutManager::toolAlignClicked,
            this, &JsonEditorWidget::openStationAlignDialog);
    connect(layoutManager_, &EditorLayoutManager::toolZoneStationClicked,
            this, &JsonEditorWidget::openZoneStationDialog);
    connect(layoutManager_, &EditorLayoutManager::floorSelectionChanged,
            this, &JsonEditorWidget::onFloorSelectionChanged);
    zoneFlashTimer_ = new QTimer(this);
    bool periodOk = false;
    const int configuredPeriod =
        QSettings().value(QStringLiteral("editor/json/zoneFlashPeriodMs"), 600)
            .toInt(&periodOk);
    zoneFlashTimer_->setInterval(qBound(200, periodOk ? configuredPeriod : 600, 5000));
    connect(zoneFlashTimer_, &QTimer::timeout, this, [this]() {
        zoneFlashPhase_ = !zoneFlashPhase_;
        refreshZoneHighlight();
    });
    connect(&workspace_, &jsonv2::JsonMapWorkspace::changed, this, [this]() {
        if (zoneStationDialog_ && zoneStationDialog_->isVisible()) {
            reloadZoneStationDialog();
            refreshZoneHighlight();
        } else {
            refreshZoneHighlight();
        }
    });
    connect(&service_, &jsonv2::JsonMapService::previewDocumentChanged,
            this, &JsonEditorWidget::refreshZoneHighlight);
    connect(layoutManager_, &EditorLayoutManager::viewChanged, this, [this](int) {
        canvas_->setViewType(viewCombo_->currentData().toString());
    });
    connect(layoutManager_, &EditorLayoutManager::vehicleInfoClicked,
            this, &JsonEditorWidget::showVehicleInfo);
    connect(layoutManager_, &EditorLayoutManager::initPoseClicked,
            this, &JsonEditorWidget::showInitPoseDialog);
    connect(layoutManager_->logWidget(), &EditorLogWidget::collapseStateChanged,
            layoutManager_, [this](bool) { layoutManager_->relayout(); });
    connect(layoutManager_, &EditorLayoutManager::importPcdClicked, this, [this]() {
        pointCloudController_->importPointCloud(
            window(), floorCombo_->currentData().toInt(), &pointCloudDirectory_,
            [this](const QString& operation, const QString& detail) {
                layoutManager_->logWidget()->log(ELogOperation::MAP_LOAD, operation, detail);
            });
    });
    connect(layoutManager_, &EditorLayoutManager::exportPcdImageClicked, this, [this]() {
        pointCloudController_->exportImage(
            window(), [this](const QString& operation, const QString& detail) {
                layoutManager_->logWidget()->log(ELogOperation::MAP_SAVE, operation, detail);
            });
    });

    connect(canvas_, &RvizEmbedWidget::leftClickSignal, this, [this](const QPointF& world) {
        if (rulerHandler_->isActive()) {
            rulerHandler_->onLeftClick(world);
            return;
        }
        if (addNodeMode_) {
            addNodeAt(world);
            layoutManager_->toolStationBtn()->setChecked(false);
            return;
        }
        const QString nodeId = nodeAt(world);
        setSelectedNodes(nodeId.isEmpty() ? QStringList() : QStringList{nodeId});
    });
    connect(canvas_, &RvizEmbedWidget::ctrlClickSignal, this,
            [this](const QPointF& world, const QPoint&) {
                const QString nodeId = nodeAt(world);
                // 空白处单击：保留当前选区
                if (nodeId.isEmpty()) return;
                QStringList selection = selectedNodeIds_;
                if (selection.contains(nodeId)) {
                    selection.removeAll(nodeId);
                } else {
                    selection.push_back(nodeId);
                }
                setSelectedNodes(selection);
            });
    connect(canvas_, &RvizEmbedWidget::boxSelectStarted,
            this, &JsonEditorWidget::beginBoxSelection);
    connect(canvas_, &RvizEmbedWidget::boxSelectUpdated,
            this, &JsonEditorWidget::updateBoxSelection);
    connect(canvas_, &RvizEmbedWidget::boxSelectFinished,
            this, [this](const std::vector<int>&) { finishBoxSelection(); });
    connect(canvas_, &RvizEmbedWidget::boxSelectCanceled,
            this, [this]() { boxSelecting_ = false; });
    connect(canvas_, &RvizEmbedWidget::rightClickSignal,
            this, &JsonEditorWidget::showMapContextMenu);
    connect(canvas_, &RvizEmbedWidget::curveControlPointClicked,
            this, [this](const QPointF& world, bool hasCtrl) {
                if (hasCtrl) beginCurveControlDrag(world);
            });
    connect(canvas_, &RvizEmbedWidget::curveControlMouseMoved, this, [this](const QPoint& screen) {
        updateCurveControlDrag(canvas_->screenToWorld(screen));
    });
    connect(canvas_, &RvizEmbedWidget::curveControlDragEnded,
            this, &JsonEditorWidget::finishCurveControlDrag);
    connect(canvas_, &RvizEmbedWidget::worldMouseMovedSignal, this, [this](const QPointF& world) {
        if (rulerHandler_->isActive()) rulerHandler_->onMouseMove(world);
    });
    connect(canvas_, &RvizEmbedWidget::keyPressedSignal, this,
            [this](int key, Qt::KeyboardModifiers) {
                if (!actions_ || !actions_->isActive()) return;
                if (key == Qt::Key_Shift) cycleVirtualPathDirection();
                else if (key == Qt::Key_Tab) commitVirtualPath();
            });

    connect(&workspace_, &jsonv2::JsonMapWorkspace::changed, this, &JsonEditorWidget::reloadFromWorkspace);
    connect(&workspace_, &jsonv2::JsonMapWorkspace::saved, this, [this](const QString& directory) {
        lastDirectory_ = directory;
        emit mapDirectoryChanged(directory);
    });
    connect(&workspace_, &jsonv2::JsonMapWorkspace::recovered, this,
            [this](const QStringList& notes) {
              if (!layoutManager_ || notes.isEmpty()) return;
              for (const QString& note : notes) {
                layoutManager_->logWidget()->log(ELogOperation::MAP_LOAD,
                                                 QStringLiteral("保存恢复"), note);
              }
            });

    configureActions();
    workspace_.newDocument();
    updateFloorCombo();
    layoutManager_->relayout();
}

JsonEditorWidget::~JsonEditorWidget() {
    delete vehiclePoseProvider_;
}

void JsonEditorWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (layoutManager_) layoutManager_->relayout();
    if (curvePanel_) curvePanel_->move(72, 82);
    // 整体旋转面板始终正上方居中
    if (groupRotatePanel_ && groupRotatePanel_->isVisible()) {
        groupRotatePanel_->adjustSize();
        const int margin = 16;
        const int x = std::max(0, (canvasRoot_->width() - groupRotatePanel_->width()) / 2);
        groupRotatePanel_->move(x, margin);
    }
}

void JsonEditorWidget::configureActions() {
    actions_ = new EditorActionSet(this, canvas_, this);
    actions_->bind(EditorActionId::NewDocument, [this]() { newDocument(); });
    actions_->bind(EditorActionId::OpenDocument, [this]() { openDirectory(); });
    actions_->bind(EditorActionId::Save, [this]() { saveDocument(); });
    actions_->bind(EditorActionId::SaveAs, [this]() { saveDocumentAs(); });
    actions_->bind(EditorActionId::Search, [this]() { showSearchDialog(); });
    actions_->bind(EditorActionId::Measure, [this]() {
        if (rulerHandler_->isActive()) rulerHandler_->finish();
        else rulerHandler_->start();
    });
    actions_->bind(EditorActionId::Undo, [this]() { undoJsonCommand(); });
    actions_->bind(EditorActionId::Redo, [this]() { redoJsonCommand(); });
    actions_->bind(EditorActionId::DeleteSelection, [this]() { deleteSelectedNodes(); });
    actions_->bind(EditorActionId::Cancel, [this]() {
        if (curvePanel_ && curvePanel_->isVisible()) {
            cancelCurveEditor();
            return;
        }
        if (rulerHandler_->isActive()) rulerHandler_->finish();
        resetMapInteraction();
    });
    actions_->bind(EditorActionId::MoveLeft, [this]() { moveSelectedNodes3d(-0.05, 0.0, 0.0); });
    actions_->bind(EditorActionId::MoveRight, [this]() { moveSelectedNodes3d(0.05, 0.0, 0.0); });
    actions_->bind(EditorActionId::MoveUp, [this]() { moveSelectedNodes3d(0.0, 0.05, 0.0); });
    actions_->bind(EditorActionId::MoveDown, [this]() { moveSelectedNodes3d(0.0, -0.05, 0.0); });
    actions_->bind(EditorActionId::MoveForward, [this]() { moveSelectedAlongHeading(0.05, 0.0); });
    actions_->bind(EditorActionId::MoveBackward, [this]() { moveSelectedAlongHeading(-0.05, 0.0); });
    actions_->bind(EditorActionId::MoveYawLeft, [this]() { moveSelectedAlongHeading(0.0, 0.05); });
    actions_->bind(EditorActionId::MoveYawRight, [this]() { moveSelectedAlongHeading(0.0, -0.05); });
    actions_->bind(EditorActionId::RotateLeft, [this]() {
        if (quickAddStationEnabled_) {
            addNodeAtVehiclePose(true);
            return;
        }
        rotateSelectedNodes(-M_PI / 36.0);
    });
    actions_->bind(EditorActionId::RotateRight, [this]() { rotateSelectedNodes(M_PI / 36.0); });
    actions_->bind(EditorActionId::MoveZUp, [this]() { moveSelectedNodes3d(0.0, 0.0, 0.05); });
    actions_->bind(EditorActionId::MoveZDown, [this]() { moveSelectedNodes3d(0.0, 0.0, -0.05); });
    actions_->bind(EditorActionId::CyclePathDirection, [this]() { cycleVirtualPathDirection(); });
    actions_->bind(EditorActionId::CommitVirtualPaths, [this]() { commitVirtualPath(); });
}

void JsonEditorWidget::undoJsonCommand() {
    commitPendingNodeTransform();
    if (!workspace_.undoStack()->canUndo()) return;
    pendingHistoryAction_ = QStringLiteral("撤销");
    workspace_.undoStack()->undo();
}

void JsonEditorWidget::redoJsonCommand() {
    commitPendingNodeTransform();
    if (!workspace_.undoStack()->canRedo()) return;
    pendingHistoryAction_ = QStringLiteral("重做");
    workspace_.undoStack()->redo();
}

void JsonEditorWidget::onJsonUndoIndexChanged(int index) {
    QUndoStack* stack = workspace_.undoStack();
    const int count = stack->count();
    if (!layoutManager_ || !layoutManager_->logWidget()) {
        lastUndoIndex_ = index;
        lastUndoCount_ = count;
        pendingHistoryAction_.clear();
        return;
    }
    if (count == 0) {
        lastUndoIndex_ = 0;
        lastUndoCount_ = 0;
        pendingHistoryAction_.clear();
        return;
    }

    QString commandText;
    if (index < lastUndoIndex_ && index < count) commandText = stack->command(index)->text();
    else if (index > lastUndoIndex_ && index > 0) commandText = stack->command(index - 1)->text();
    else if (count > lastUndoCount_ && index > 0) commandText = stack->command(index - 1)->text();

    if (!commandText.isEmpty()) {
        const QString description = pendingHistoryAction_.isEmpty()
            ? commandText : QStringLiteral("%1：%2").arg(pendingHistoryAction_, commandText);
        layoutManager_->logWidget()->log(
            pendingHistoryAction_.isEmpty() ? jsonLogOperation(commandText) : ELogOperation::OTHER,
            description, QStringLiteral("JSON schema_v2"));
    }
    lastUndoIndex_ = index;
    lastUndoCount_ = count;
    pendingHistoryAction_.clear();
}

void JsonEditorWidget::showSearchDialog() {
    QVector<EditorSearchRecord> records;
    records.reserve(service_.document().nodes.size());
    for (const jsonv2::JsonNode& node : service_.document().nodes) {
        EditorSearchRecord record;
        record.id = node.id;
        record.name = node.name;
        record.category = QStringLiteral("JSON 节点");
        record.x = node.position.x;
        record.y = node.position.y;
        record.z = node.position.z;
        const jsonv2::JsonQuaternion& q = node.quaternion;
        record.yawDegrees = std::atan2(2.0 * (q.w * q.z + q.x * q.y),
                                       1.0 - 2.0 * (q.y * q.y + q.z * q.z)) * 180.0 / M_PI;
        records.push_back(record);
    }
    if (!searchDialog_) {
        searchDialog_ = new EditorSearchDialog(canvas_, records, this);
        connect(searchDialog_, &EditorSearchDialog::recordSelected, this,
                [this](const QString& id, double, double, double, double) {
                    setSelectedNodes(QStringList{id});
                });
    } else {
        searchDialog_->setRecords(records);
    }
    DialogPresenter::present(searchDialog_, this);
}

void JsonEditorWidget::moveSelectedNodes3d(double dx, double dy, double dz) {
    if (groupRotateActive_) {
        // 整体旋转预览中：移动吸收进预览，直接叠加到 document_、不单独提交
        service_.previewMoveNodes(selectedNodeIds_, dx, dy, dz);
        if (markerPublisher_) markerPublisher_->publish();
        // XY 移动会改变选区包围盒中心：角度清0、中心按当前位置重算。
        // 升降(dz)不改变 XY 中心，故不清0。
        if (std::abs(dx) > 1e-12 || std::abs(dy) > 1e-12) {
            groupRotateLastAngleDeg_ = 0.0;
            if (groupRotateAngleEdit_) {
                groupRotateAngleEdit_->blockSignals(true);
                groupRotateAngleEdit_->setValue(0.0);
                groupRotateAngleEdit_->blockSignals(false);
            }
            refreshGroupRotateUi();
        }
        return;
    }
    beginNodeTransformPreview(QStringLiteral("move"));
    if (service_.previewMoveNodes(selectedNodeIds_, dx, dy, dz)) {
        transformCommitTimer_->start();
    }
}

void JsonEditorWidget::moveSelectedAlongHeading(double forward, double lateral) {
    if (selectedNodeIds_.size() != 1) return;
    const jsonv2::JsonNode* node = service_.node(selectedNodeIds_.front());
    if (!node) return;
    const jsonv2::JsonQuaternion& q = node->quaternion;
    const double yaw = std::atan2(2.0 * (q.w * q.z + q.x * q.y),
                                  1.0 - 2.0 * (q.y * q.y + q.z * q.z));
    const double dx = forward * std::cos(yaw) - lateral * std::sin(yaw);
    const double dy = forward * std::sin(yaw) + lateral * std::cos(yaw);
    moveSelectedNodes3d(dx, dy, 0.0);
}

void JsonEditorWidget::alignSelectedPrePointToStockYaw() {
    if (selectedNodeIds_.size() != 1) return;
    const QString stockNodeId = selectedNodeIds_.front();
    const jsonv2::JsonNode* stock = service_.node(stockNodeId);
    if (!stock) return;

    bool isStock = false;
    for (const jsonv2::JsonBinding& binding : service_.document().bindings) {
        if (binding.pointId == stockNodeId && binding.type == QStringLiteral("STOCK")) {
            isStock = true;
            break;
        }
    }
    if (!isStock) {
        QMessageBox::information(this, QStringLiteral("调整进库前点"),
                                 QStringLiteral("当前节点不是库位点。"));
        return;
    }

    const QVector<jsonv2::StockPrePointCandidate> candidates =
        service_.stockPrePointCandidates(stockNodeId);
    if (candidates.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("调整进库前点"),
                                 QStringLiteral("未找到可进入该库位的相邻点。"));
        return;
    }

    QString selectedId;
    if (candidates.size() == 1) {
        selectedId = candidates.front().nodeId;
    } else {
        QStringList items;
        for (const auto& candidate : candidates) {
            const jsonv2::JsonNode* node = service_.node(candidate.nodeId);
            QString label = candidate.nodeId;
            if (node && !node->name.isEmpty())
                label = QStringLiteral("%1 (%2)").arg(node->name, candidate.nodeId);
            QStringList edgeIds;
            for (const int edgeIndex : candidate.edgeIndices) {
                if (edgeIndex >= 0 && edgeIndex < service_.document().edges.size())
                    edgeIds.append(jsonv2::edgeIdText(service_.document().edges.at(edgeIndex).id));
            }
            if (!edgeIds.isEmpty()) label += QStringLiteral("  [边 %1]").arg(edgeIds.join(QStringLiteral(", ")));
            items.push_back(label);
        }
        bool ok = false;
        const QString choice = QInputDialog::getItem(
            this, QStringLiteral("选择进库前点"),
            QStringLiteral("可进入库位 %1 的相邻点").arg(stock->name), items, 0, false, &ok);
        if (!ok) return;
        const int index = items.indexOf(choice);
        if (index < 0 || index >= candidates.size()) return;
        selectedId = candidates.at(index).nodeId;
    }

    QString errorMessage;
    if (!service_.alignPrePointToStockYaw(stockNodeId, selectedId, &errorMessage) &&
        !errorMessage.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("调整进库前点"), errorMessage);
    }
}

void JsonEditorWidget::rotateSelectedNodes(double radians) {
    if (groupRotateActive_) {
        // 整体旋转预览中：单点旋转吸收进预览，直接叠加到 document_、不单独提交
        service_.previewRotateNodes(selectedNodeIds_, radians);
        if (markerPublisher_) markerPublisher_->publish();
        return;
    }
    beginNodeTransformPreview(QStringLiteral("rotate"));
    if (service_.previewRotateNodes(selectedNodeIds_, radians)) {
        transformCommitTimer_->start();
    }
}

void JsonEditorWidget::beginNodeTransformPreview(const QString& kind) {
    if (selectedNodeIds_.isEmpty()) return;
    QStringList ids = selectedNodeIds_;
    ids.sort();
    if (transformPreviewActive_ &&
        (transformPreviewKind_ != kind || transformPreviewNodeIds_ != ids)) {
        commitPendingNodeTransform();
    }
    if (!transformPreviewActive_) {
        transformPreviewActive_ = true;
        transformPreviewKind_ = kind;
        transformPreviewNodeIds_ = ids;
    }
}

void JsonEditorWidget::commitPendingNodeTransform() {
    if (!transformPreviewActive_) return;
    transformCommitTimer_->stop();
    const QString kind = transformPreviewKind_;
    const QStringList ids = transformPreviewNodeIds_;
    transformPreviewActive_ = false;
    transformPreviewKind_.clear();
    transformPreviewNodeIds_.clear();
    service_.commitPreviewNodeTransforms(
        ids,
        kind == QStringLiteral("rotate") ? QStringLiteral("旋转 JSON 节点")
                                          : QStringLiteral("移动 JSON 节点"),
        kind + QLatin1Char(':') + ids.join(QLatin1Char(',')));
}

// ==================== 框选整体旋转 ====================

void JsonEditorWidget::refreshGroupRotateUi() {
    if (!groupRotatePanel_) return;

    // 无选中：隐藏面板并清除中心标记
    if (selectedNodeIds_.isEmpty()) {
        groupRotatePanel_->hide();
        if (markerPublisher_) markerPublisher_->clearGroupRotateCenter();
        return;
    }

    // 计算选区包围盒中心（XY 分量），同时检查是否跨楼层
    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();
    int floor = -1;
    bool sameFloor = true;
    bool found = false;
    for (const QString& id : selectedNodeIds_) {
        const jsonv2::JsonNode* node = service_.node(id);
        if (!node) continue;
        found = true;
        if (floor < 0) floor = node->floor;
        else if (node->floor != floor) sameFloor = false;
        minX = std::min(minX, node->position.x);
        minY = std::min(minY, node->position.y);
        maxX = std::max(maxX, node->position.x);
        maxY = std::max(maxY, node->position.y);
    }

    if (!found) {
        groupRotatePanel_->hide();
        if (markerPublisher_) markerPublisher_->clearGroupRotateCenter();
        return;
    }

    groupRotateCenter_ = QPointF((minX + maxX) / 2.0, (minY + maxY) / 2.0);

    // 中心坐标文字显示；跨楼层/单站点给出提示
    if (groupRotateCenterLabel_) {
        QString text = QStringLiteral("中心 (%1, %2)")
                           .arg(groupRotateCenter_.x(), 0, 'f', 2)
                           .arg(groupRotateCenter_.y(), 0, 'f', 2);
        if (!sameFloor) text += QStringLiteral("（跨楼层不可旋转）");
        else if (selectedNodeIds_.size() == 1) text += QStringLiteral("（单站点：等效原地转头）");
        groupRotateCenterLabel_->setText(text);
    }

    // 按钮可用性：跨楼层禁止整体旋转；旋转中锁定"整体旋转"入口
    if (groupRotateBtn_) groupRotateBtn_->setEnabled(sameFloor && !groupRotateActive_);
    if (groupRotateApplyBtn_) groupRotateApplyBtn_->setEnabled(groupRotateActive_);
    if (groupRotateCancelBtn_) groupRotateCancelBtn_->setEnabled(groupRotateActive_);

    // 中心 Mark：与文字显示一致，跨楼层不显示
    if (markerPublisher_) {
        if (sameFloor) markerPublisher_->setGroupRotateCenter(groupRotateCenter_);
        else markerPublisher_->clearGroupRotateCenter();
    }

    // 正上方居中浮层：水平居中、贴顶
    groupRotatePanel_->adjustSize();
    const int margin = 16;
    const int x = std::max(0, (canvasRoot_->width() - groupRotatePanel_->width()) / 2);
    groupRotatePanel_->move(x, margin);
    groupRotatePanel_->show();
    groupRotatePanel_->raise();
}

void JsonEditorWidget::beginGroupRotate() {
    if (selectedNodeIds_.isEmpty()) return;
    if (transformPreviewActive_) commitPendingNodeTransform();

    // 记录预览基线，之后每次角度变化都基于该快照重算，避免累积叠加
    groupRotateBaseDoc_ = service_.document();
    groupRotateActive_ = true;
    // 角度增量应用：进入预览时已应用角度归零（角度框表示自此刻起的绝对角度）
    groupRotateLastAngleDeg_ = 0.0;

    // 发布"原位置"幽灵标记（蓝色球体 + 朝向箭头 + 路线），便于对比旋转前后
    if (markerPublisher_) {
        QVector<jsonv2::JsonPoint> origins;
        QVector<jsonv2::JsonQuaternion> originQuats;
        origins.reserve(selectedNodeIds_.size());
        originQuats.reserve(selectedNodeIds_.size());
        for (const QString& id : selectedNodeIds_) {
            const jsonv2::JsonNode* node = groupRotateBaseDoc_.node(id);
            if (!node) continue;
            origins.push_back(node->position);
            originQuats.push_back(node->quaternion);
        }

        // 收集"原位置"路线：至少一端在选区内的边，用基线坐标连线。
        QSet<QString> selectedSet;
        for (const QString& id : selectedNodeIds_) selectedSet.insert(id);
        QVector<jsonv2::JsonPoint> pathStarts;
        QVector<jsonv2::JsonPoint> pathEnds;
        for (const jsonv2::JsonEdge& edge : groupRotateBaseDoc_.edges) {
            const bool fromSelected = selectedSet.contains(edge.from);
            const bool toSelected = selectedSet.contains(edge.to);
            if (!fromSelected && !toSelected) continue;
            const jsonv2::JsonNode* from = groupRotateBaseDoc_.node(edge.from);
            const jsonv2::JsonNode* to = groupRotateBaseDoc_.node(edge.to);
            if (!from || !to) continue;
            pathStarts.push_back(from->position);
            pathEnds.push_back(to->position);
        }

        markerPublisher_->setGroupRotateOrigin(origins, originQuats, pathStarts, pathEnds);
    }

    // 复位角度输入（默认 0 = 无旋转）
    if (groupRotateAngleEdit_) {
        groupRotateAngleEdit_->blockSignals(true);
        groupRotateAngleEdit_->setValue(0.0);
        groupRotateAngleEdit_->blockSignals(false);
    }

    applyGroupRotatePreview();
    refreshGroupRotateUi();
}

void JsonEditorWidget::applyGroupRotatePreview() {
    if (!groupRotateActive_) return;
    if (selectedNodeIds_.isEmpty()) return;

    // 角度框表示自点击"整体旋转"起的绝对角度；内部按差值增量应用，
    // 这样预览期间叠加的移动/单点旋转/升降快捷键效果不会被"回到基线"抹掉。
    const double newDeg = groupRotateAngleEdit_ ? groupRotateAngleEdit_->value() : 0.0;
    const double deltaDeg = newDeg - groupRotateLastAngleDeg_;
    if (std::abs(deltaDeg) < 1e-9) return;
    groupRotateLastAngleDeg_ = newDeg;
    const double radians = deltaDeg * M_PI / 180.0;

    // 在 document_ 当前状态上叠加差值旋转（不回到基线）
    service_.previewRotateNodesAroundCenter(selectedNodeIds_,
                                            groupRotateCenter_.x(),
                                            groupRotateCenter_.y(),
                                            radians);
    if (markerPublisher_) markerPublisher_->publish();
}

void JsonEditorWidget::commitGroupRotate() {
    if (!groupRotateActive_) return;
    groupRotateActive_ = false;
    if (groupRotatePreviewTimer_) groupRotatePreviewTimer_->stop();
    groupRotateLastAngleDeg_ = 0.0;
    // 提交后把键盘焦点还给画布，便于继续用快捷键衔接操作
    if (canvas_) canvas_->focusRenderPanel();

    // 提交进撤销栈：replaceNodeTransforms 原子替换并内建撤销。
    // document_ 相对基线已包含「整体旋转 + 预览期间吸收的快捷键」净变化，一次提交。
    const QStringList ids = selectedNodeIds_;
    QString mergeKey = QStringLiteral("groupRotate:");
    for (const QString& id : ids) mergeKey += id + QLatin1Char(',');
    service_.commitPreviewNodeTransforms(ids, QStringLiteral("整体旋转 JSON 节点"), mergeKey);

    if (markerPublisher_) {
        markerPublisher_->clearGroupRotateOrigin();
        markerPublisher_->publish();
    }
    refreshGroupRotateUi();
}

void JsonEditorWidget::cancelGroupRotate() {
    if (!groupRotateActive_) return;
    groupRotateActive_ = false;
    if (groupRotatePreviewTimer_) groupRotatePreviewTimer_->stop();
    groupRotateLastAngleDeg_ = 0.0;
    // 取消后把键盘焦点还给画布，便于继续用快捷键衔接操作
    if (canvas_) canvas_->focusRenderPanel();

    // 还原到旋转前的基线快照
    service_.previewDocument(groupRotateBaseDoc_);
    if (markerPublisher_) {
        markerPublisher_->clearGroupRotateOrigin();
        markerPublisher_->publish();
    }
    refreshGroupRotateUi();
}

void JsonEditorWidget::cycleVirtualPathDirection() {
    if (virtualNodeOrder_.size() < 2) return;
    virtualDirection_ = nextVirtualPathDirection(virtualDirection_);
    updateVirtualPathPreview();
}

bool JsonEditorWidget::confirmBidirectionalCurveCompletion(const QStringList& nodeIds,
                                                           const QString& direction,
                                                           QWidget* parent) const {
    if (direction != QStringLiteral("BOTH")) return true;
    const QVector<int> curves = service_.curvesToCompleteBidirectionally(nodeIds);
    if (curves.isEmpty()) return true;

    QStringList routes;
    constexpr int maxListedRoutes = 8;
    for (int index : curves.mid(0, maxListedRoutes)) {
        const auto& edge = service_.document().edges.at(index);
        routes.push_back(QStringLiteral("%1 → %2").arg(edge.from, edge.to));
    }
    if (curves.size() > maxListedRoutes)
        routes.push_back(QStringLiteral("另有 %1 条曲线").arg(curves.size() - maxListedRoutes));

    const QPointer<QWidget> owner(parent);
    QMessageBox confirmation(QMessageBox::Question, QStringLiteral("确认改为双向"),
        QStringLiteral("是否将已有单向曲线改为双向？\n\n%1").arg(routes.join(QLatin1Char('\n'))),
        QMessageBox::Yes | QMessageBox::No, parent);
    confirmation.setTextFormat(Qt::PlainText);
    confirmation.setDefaultButton(QMessageBox::No);
    const int answer = confirmation.exec();
    if (!owner || !owner->isEnabled() || !owner->isVisible()) return false;
    if (answer == QMessageBox::Yes) return true;

    QMessageBox::warning(owner, QStringLiteral("路径冲突"),
                         QStringLiteral("双向路径与已有单向曲线冲突，已取消本次操作。"));
    return false;
}

void JsonEditorWidget::commitVirtualPath() {
    if (virtualNodeOrder_.size() < 2 || QApplication::activeModalWidget()) return;
    QStringList nodes = virtualNodeOrder_;
    if (isReverseVirtualPathDirection(virtualDirection_)) std::reverse(nodes.begin(), nodes.end());
    const QString direction = isBidirectionalVirtualPathDirection(virtualDirection_)
                                  ? QStringLiteral("BOTH") : QStringLiteral("ONE");
    if (!confirmBidirectionalCurveCompletion(nodes, direction, this)) {
        markerPublisher_->setVirtualPath();
        markerPublisher_->publish();
        return;
    }
    if (service_.createEdgeSequence(nodes, direction)) {
        activeCurveEdge_ = -1;
        setSelectedNodes(QStringList());
        markerPublisher_->publish();
    }
}

void JsonEditorWidget::updateVirtualPathPreview() {
    virtualNodeOrder_ = orderedVirtualNodes();
    if (!markerPublisher_ || virtualNodeOrder_.size() < 2) {
        if (markerPublisher_) markerPublisher_->setVirtualPath();
        return;
    }
    QStringList previewNodes = virtualNodeOrder_;
    if (isReverseVirtualPathDirection(virtualDirection_))
        std::reverse(previewNodes.begin(), previewNodes.end());
    markerPublisher_->setVirtualPaths(
        previewNodes, isBidirectionalVirtualPathDirection(virtualDirection_)
                          ? QStringLiteral("BOTH") : QStringLiteral("ONE"));
}

QStringList JsonEditorWidget::orderedVirtualNodes() const {
    if (selectedNodeIds_.size() < 2) return QStringList();
    struct PositionedNode {
        QString id;
        double x;
        double y;
    };
    QVector<PositionedNode> nodes;
    nodes.reserve(selectedNodeIds_.size());
    double meanX = 0.0;
    double meanY = 0.0;
    for (const QString& id : selectedNodeIds_) {
        const jsonv2::JsonNode* node = service_.node(id);
        if (!node) continue;
        nodes.push_back({id, node->position.x, node->position.y});
        meanX += node->position.x;
        meanY += node->position.y;
    }
    if (nodes.size() < 2) return QStringList();
    meanX /= nodes.size();
    meanY /= nodes.size();
    double varX = 0.0;
    double varY = 0.0;
    double covariance = 0.0;
    for (const PositionedNode& node : nodes) {
        const double dx = node.x - meanX;
        const double dy = node.y - meanY;
        varX += dx * dx;
        varY += dy * dy;
        covariance += dx * dy;
    }
    if (varX < 1e-6 && varY < 1e-6) return QStringList();

    bool sortByX = varX >= varY;
    if (nodes.size() > 2 && varX >= 1e-6 && varY >= 1e-6) {
        const double slope = covariance / varX;
        double residual = 0.0;
        for (const PositionedNode& node : nodes) {
            const double fittedY = meanY + slope * (node.x - meanX);
            residual += (node.y - fittedY) * (node.y - fittedY);
        }
        const double rSquared = 1.0 - residual / varY;
        if (rSquared <= 0.80) return QStringList();
    }
    std::sort(nodes.begin(), nodes.end(), [sortByX](const PositionedNode& first,
                                                    const PositionedNode& second) {
        return sortByX ? first.x < second.x : first.y < second.y;
    });
    QStringList result;
    for (const PositionedNode& node : nodes) result.push_back(node.id);
    return result;
}

void JsonEditorWidget::updateFloorCombo() {
    if (!floorCombo_) return;
    const int previous = floorCombo_->currentData().toInt();
    QSet<int> floors;
    for (const jsonv2::JsonNode& node : workspace_.document().nodes) floors.insert(node.floor);
    QList<int> ordered = floors.values();
    std::sort(ordered.begin(), ordered.end());
    floorCombo_->blockSignals(true);
    floorCombo_->clear();
    if (ordered.isEmpty()) ordered.push_back(1);
    for (int floor : ordered) floorCombo_->addItem(QStringLiteral("%1楼").arg(floor), floor);
    int index = floorCombo_->findData(previous);
    if (index < 0) index = 0;
    floorCombo_->setCurrentIndex(index);
    floorCombo_->blockSignals(false);
    canvas_->setProperty("jsonFloor", floorCombo_->currentData());
    if (markerPublisher_) markerPublisher_->setFloor(floorCombo_->currentData().toInt());
    PointCloudManager::instance().setCurrentFloor(floorCombo_->currentData().toInt());
    if (zoneStationDialog_ && zoneStationDialog_->isVisible())
        reloadZoneStationDialog();
    refreshZoneHighlight();
}

QVector<ZoneStation> JsonEditorWidget::zoneStationRows(int floor) const {
    QVector<ZoneStation> rows;
    const jsonv2::JsonMapDocument& document = service_.document();
    QMap<QString, const jsonv2::JsonNode*> nodesById;
    for (const jsonv2::JsonNode& node : document.nodes) nodesById.insert(node.id, &node);

    for (const jsonv2::JsonZone& zone : document.zones) {
        QSet<QString> seenInZone;
        for (const jsonv2::JsonZoneMember& member : zone.members) {
            if (member.type != QStringLiteral("node_group") &&
                member.type != QStringLiteral("polygon")) continue;
            for (const QString& nodeId : member.nodes) {
                if (seenInZone.contains(nodeId)) continue;
                seenInZone.insert(nodeId);
                const jsonv2::JsonNode* node = nodesById.value(nodeId, nullptr);
                if (!node || node->floor != floor) continue;

                ZoneStation row;
                row.zoneId = zone.id;
                row.zoneName = zone.name;
                row.zoneType = zone.type;
                row.subTypes = zone.subTypes;
                row.nodeId = node->id;
                row.nodeName = node->name;
                row.floor = node->floor;
                row.x = node->position.x;
                row.y = node->position.y;
                row.z = node->position.z;
                rows.push_back(row);
            }
        }
    }
    return rows;
}

QVector<ZoneHighlightStation> JsonEditorWidget::zoneHighlightStations(int floor) const {
    QVector<ZoneHighlightStation> stations;
    QSet<QString> seen;
    for (const ZoneStation& row : zoneStationRows(floor)) {
        if (seen.contains(row.nodeId)) continue;
        seen.insert(row.nodeId);
        stations.push_back({row.nodeId, row.x, row.y, row.z});
    }
    return stations;
}

void JsonEditorWidget::onFloorSelectionChanged(int index) {
    if (index < 0 || !floorCombo_) return;
    const int floor = floorCombo_->itemData(index).toInt();
    commitPendingNodeTransform();
    // 曲线面板绑定的是打开时楼层的端点，切楼层后必须先放弃该编辑目标。
    if (curvePanel_ && curvePanel_->isVisible()) cancelCurveEditor();
    canvas_->setProperty("jsonFloor", floor);
    if (markerPublisher_) markerPublisher_->setFloor(floor);
    PointCloudManager::instance().setCurrentFloor(floor);

    // 与 TXT 编辑器一致：切换楼层后清除旧楼层的选择和路径高亮。
    boxSelecting_ = false;
    canvas_->cancelBoxSelection();
    setSelectedNodes(QStringList());
    activeCurveEdge_ = -1;
    draggingCurveControl_ = -1;
    curveDragChanged_ = false;
    canvas_->setCurveControlModeActive(false);
    canvas_->setCurveControlDragActive(false);
    if (markerPublisher_) {
        markerPublisher_->setActiveCurveEdge(-1);
    }

    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();
    int count = 0;
    for (const jsonv2::JsonNode& node : workspace_.document().nodes) {
        if (node.floor != floor) continue;
        minX = std::min(minX, node.position.x);
        minY = std::min(minY, node.position.y);
        maxX = std::max(maxX, node.position.x);
        maxY = std::max(maxY, node.position.y);
        ++count;
    }
    if (count > 1) {
        canvas_->focusOnRegion(minX, minY, maxX, maxY);
    } else if (count == 1) {
        geometry_msgs::Point center;
        center.x = minX;
        center.y = minY;
        center.z = 0.0;
        canvas_->focusOnPoint(center);
    }
    canvas_->update();
    if (zoneStationDialog_ && zoneStationDialog_->isVisible())
        reloadZoneStationDialog();
    refreshZoneHighlight();
}

QJsonObject JsonEditorWidget::nodeById(const QString& nodeId) const {
    const jsonv2::JsonNode* node = service_.node(nodeId);
    return node ? jsonv2::JsonMapCodec::encodeNode(*node) : QJsonObject();
}

QString JsonEditorWidget::nodeAt(const QPointF& world, double tolerance) const {
    return service_.nodeAt(world, floorCombo_->currentData().toInt(), tolerance);
}

void JsonEditorWidget::setSelectedNodes(const QStringList& nodeIds) {
    selectionFromBox_ = false;
    if (transformPreviewActive_ && nodeIds != selectedNodeIds_) {
        commitPendingNodeTransform();
    }
    // 重新框选时退出整体旋转预览态，还原基线
    if (groupRotateActive_) cancelGroupRotate();
    const QStringList previous = selectedNodeIds_;
    selectedNodeIds_.clear();
    for (const QString& id : nodeIds) {
        if (!id.isEmpty() && !selectedNodeIds_.contains(id) && !nodeById(id).isEmpty()) {
            selectedNodeIds_.push_back(id);
        }
    }
    if (selectedNodeIds_ != previous) virtualDirection_ = kDefaultVirtualPathDirection;
    markerPublisher_->setSelectedNodes(selectedNodeIds_);
    updateVirtualPathPreview();
    refreshAvoidancePreview();
    refreshGroupRotateUi();
}

void JsonEditorWidget::refreshAvoidancePreview() {
    if (!markerPublisher_) return;
    applyAvoidancePreview(avoidancePreviewEdgeIndices(), {});
}

QVector<int> JsonEditorWidget::avoidancePreviewEdgeIndices() const {
    if (selectedNodeIds_.size() < 2) return {};
    // 只显示两端都被选中的路径，避免多选时混入整张地图的关联路径。
    return associatedEdgeIndices(selectedNodeIds_, true);
}

void JsonEditorWidget::applyAvoidancePreview(
    const QVector<int>& edgeIndices, const QMap<int, jsonv2::JsonAvoidance>& overrides) {
    if (!markerPublisher_) return;
    QVector<QString> edgeIds;
    QMap<QString, jsonv2::JsonAvoidance> keyedOverrides;
    const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
    for (int index : edgeIndices) {
        if (index < 0 || index >= edges.size()) continue;
        const QString key = jsonv2::edgeIdKey(edges.at(index).id);
        if (!edgeIds.contains(key)) edgeIds.push_back(key);
        const auto override = overrides.constFind(index);
        if (override != overrides.constEnd()) keyedOverrides.insert(key, override.value());
    }
    markerPublisher_->setAvoidancePreview(edgeIds, keyedOverrides);
}

void JsonEditorWidget::setAvoidancePreviewEnabled(bool enabled) {
    if (avoidancePreviewEnabled_ == enabled) return;
    avoidancePreviewEnabled_ = enabled;
    if (!markerPublisher_) return;
    markerPublisher_->setAvoidancePreviewEnabled(enabled);
    if (enabled) refreshAvoidancePreview();
}

bool JsonEditorWidget::avoidancePreviewEnabled() const {
    return avoidancePreviewEnabled_;
}

void JsonEditorWidget::setQuickAddStationEnabled(bool enabled) {
    quickAddStationEnabled_ = enabled;
}

bool JsonEditorWidget::quickAddStationEnabled() const {
    return quickAddStationEnabled_;
}

void JsonEditorWidget::focusCanvas() {
    if (canvas_) canvas_->focusRenderPanel();
}

void JsonEditorWidget::showAddNodeMenu(bool enabled) {
    if (!enabled) {
        addNodeMode_ = false;
        return;
    }
    QMenu menu(this);
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background-color: #2b2b2b; color: white; border: 1px solid #444; }"
        "QMenu::item:selected { background-color: #4a90d9; }"));
    QAction* vehicle = menu.addAction(QStringLiteral("基于车辆位姿添加站点"));
    vehicle->setToolTip(QStringLiteral("在车辆当前位置添加站点（需要订阅 /current_pose）"));
    QAction* batch = menu.addAction(QStringLiteral("批量添加站点..."));
    batch->setToolTip(QStringLiteral("根据设置的距离和方向批量添加站点"));
    menu.addSeparator();
    QAction* manual = menu.addAction(QStringLiteral("手动点击添加站点"));
    manual->setToolTip(QStringLiteral("在地图上点击位置添加站点"));
    QToolButton* button = layoutManager_->toolStationBtn();
    QAction* selected = menu.exec(button->mapToGlobal(QPoint(0, button->height())));
    if (selected == vehicle) {
        button->setChecked(false);
        addNodeAtVehiclePose();
    } else if (selected == batch) {
        button->setChecked(false);
        showBatchAddNodeDialog();
    } else if (selected == manual) {
        addNodeMode_ = true;
        button->setChecked(true);
    } else {
        addNodeMode_ = false;
        button->setChecked(false);
    }
}

void JsonEditorWidget::addNodeAtVehiclePose(bool notifyIfUnavailable) {
    geometry_msgs::Pose pose;
    if (!vehiclePoseProvider_->pose(&pose)) {
        if (notifyIfUnavailable) {
            QMessageBox::information(
                this, QStringLiteral("车辆位姿无效"),
                QStringLiteral("未收到 /current_pose，无法在车体位置添加站点。"));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("车辆位姿无效"),
                                  QStringLiteral("未收到 /current_pose，是否在原点添加站点？"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
            != QMessageBox::Yes) return;
        pose.orientation.w = 1.0;
    }
    QString id;
    const jsonv2::JsonPoint position{pose.position.x, pose.position.y, pose.position.z};
    const jsonv2::JsonQuaternion quaternion{
        pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w};
    if (!service_.addNode(floorCombo_->currentData().toInt(), position, quaternion, &id)) return;
    setSelectedNodes(QStringList{id});
}

void JsonEditorWidget::showBatchAddNodeDialog() {
    commitPendingNodeTransform();
    const int floor = floorCombo_->currentData().toInt();

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("批量添加站点"));
    dialog.setMinimumWidth(480);
    auto* layout = new QVBoxLayout(&dialog);

    auto* baseGroup = new QGroupBox(QStringLiteral("基准点设置"), &dialog);
    auto* baseLayout = new QVBoxLayout(baseGroup);
    auto* baseTypeLayout = new QHBoxLayout();
    auto* vehicleRadio = new QRadioButton(QStringLiteral("以车辆当前位置为基准"), baseGroup);
    auto* stationRadio = new QRadioButton(QStringLiteral("以已有站点为基准"), baseGroup);
    vehicleRadio->setChecked(true);
    baseTypeLayout->addWidget(vehicleRadio);
    baseTypeLayout->addWidget(stationRadio);
    baseTypeLayout->addStretch();
    baseLayout->addLayout(baseTypeLayout);

    auto* vehiclePose = new QLabel(baseGroup);
    vehiclePose->setWordWrap(true);
    baseLayout->addWidget(vehiclePose);

    auto* stationForm = new QFormLayout();
    auto* station = new QComboBox(baseGroup);
    station->setMinimumWidth(260);
    for (const jsonv2::JsonNode& node : service_.document().nodes) {
        if (node.floor != floor) continue;
        const QString label = node.name.isEmpty()
            ? node.id : QStringLiteral("%1 (%2)").arg(node.id, node.name);
        station->addItem(label, node.id);
    }
    if (selectedNodeIds_.size() == 1) {
        const int selectedIndex = station->findData(selectedNodeIds_.front());
        if (selectedIndex >= 0) {
            station->setCurrentIndex(selectedIndex);
            stationRadio->setChecked(true);
        }
    }
    auto* stationPose = new QLabel(baseGroup);
    stationPose->setWordWrap(true);
    stationForm->addRow(QStringLiteral("选择站点"), station);
    stationForm->addRow(QStringLiteral("站点位姿"), stationPose);
    baseLayout->addLayout(stationForm);
    layout->addWidget(baseGroup);

    auto* paramsGroup = new QGroupBox(QStringLiteral("批量参数"), &dialog);
    auto* form = new QFormLayout(paramsGroup);
    auto* count = new QSpinBox(paramsGroup);
    count->setRange(1, 100);
    count->setValue(5);
    count->setSuffix(QStringLiteral(" 个"));
    auto* distance = new QDoubleSpinBox(paramsGroup);
    distance->setRange(0.1, 100.0);
    distance->setDecimals(1);
    distance->setValue(2.0);
    distance->setSuffix(QStringLiteral(" m"));
    auto* direction = new QComboBox(paramsGroup);
    direction->addItem(QStringLiteral("前方"), 0.0);
    direction->addItem(QStringLiteral("后方"), 180.0);
    direction->addItem(QStringLiteral("左侧"), 90.0);
    direction->addItem(QStringLiteral("右侧"), -90.0);
    direction->addItem(QStringLiteral("左前"), 45.0);
    direction->addItem(QStringLiteral("右前"), -45.0);
    direction->addItem(QStringLiteral("左后"), 135.0);
    direction->addItem(QStringLiteral("右后"), -135.0);
    direction->addItem(QStringLiteral("自定义角度"), QVariant());
    auto* customAngle = new QDoubleSpinBox(paramsGroup);
    customAngle->setRange(-180.0, 180.0);
    customAngle->setDecimals(1);
    customAngle->setSuffix(QStringLiteral(" deg"));
    customAngle->setEnabled(false);
    auto* alignWithBase = new QCheckBox(QStringLiteral("新站点与基准点朝向对齐"), paramsGroup);
    form->addRow(QStringLiteral("添加数量"), count);
    form->addRow(QStringLiteral("站点间距"), distance);
    form->addRow(QStringLiteral("添加方向"), direction);
    form->addRow(QStringLiteral("自定义绝对角"), customAngle);
    form->addRow(QString(), alignWithBase);
    layout->addWidget(paramsGroup);

    auto* previewGroup = new QGroupBox(QStringLiteral("位置预览"), &dialog);
    auto* previewLayout = new QVBoxLayout(previewGroup);
    auto* showMapPreview = new QCheckBox(QStringLiteral("在地图上显示虚拟站点预览"), previewGroup);
    showMapPreview->setChecked(false);
    auto* previewText = new QLabel(previewGroup);
    previewText->setWordWrap(true);
    previewText->setStyleSheet(QStringLiteral(
        "font-family: monospace; color: #d0d0d0; background: #2a2a2a; "
        "padding: 8px; border-radius: 3px;"));
    previewLayout->addWidget(showMapPreview);
    previewLayout->addWidget(previewText);
    layout->addWidget(previewGroup);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         Qt::Horizontal, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    auto calculate = [this, floor, vehicleRadio, station, count, distance, direction,
                      customAngle, alignWithBase](
        QVector<jsonv2::JsonPoint>* positions,
        QVector<jsonv2::JsonQuaternion>* quaternions,
        QString* baseDescription) {
        jsonv2::JsonPoint basePosition;
        jsonv2::JsonQuaternion baseQuaternion;
        if (vehicleRadio->isChecked()) {
            geometry_msgs::Pose pose;
            if (!vehiclePoseProvider_->pose(&pose)) {
                if (baseDescription) *baseDescription = QStringLiteral("尚未收到 /current_pose");
                return false;
            }
            basePosition = {pose.position.x, pose.position.y, pose.position.z};
            baseQuaternion = {pose.orientation.x, pose.orientation.y,
                              pose.orientation.z, pose.orientation.w};
        } else {
            const QString baseId = station->currentData().toString();
            const jsonv2::JsonNode* node = service_.node(baseId);
            if (!node || node->floor != floor) {
                if (baseDescription) *baseDescription = QStringLiteral("基准站点不存在");
                return false;
            }
            basePosition = node->position;
            baseQuaternion = node->quaternion;
        }
        const double baseYaw = jsonv2::jsonQuaternionYaw(baseQuaternion);
        if (baseDescription) {
            *baseDescription = QStringLiteral("X: %1, Y: %2, Z: %3, Yaw: %4 deg, Q: [%5, %6, %7, %8]")
                .arg(basePosition.x, 0, 'f', 3).arg(basePosition.y, 0, 'f', 3)
                .arg(basePosition.z, 0, 'f', 3).arg(baseYaw * 180.0 / M_PI, 0, 'f', 1)
                .arg(baseQuaternion.x, 0, 'f', 3).arg(baseQuaternion.y, 0, 'f', 3)
                .arg(baseQuaternion.z, 0, 'f', 3).arg(baseQuaternion.w, 0, 'f', 3);
        }
        jsonv2::JsonBatchNodeRequest request;
        request.basePosition = basePosition;
        request.baseQuaternion = baseQuaternion;
        request.count = count->value();
        request.distance = distance->value();
        request.customAngleDegrees = customAngle->value();
        request.alignWithBase = alignWithBase->isChecked();
        if (!direction->currentData().isValid()) {
            request.direction = jsonv2::JsonBatchNodeDirection::CustomAngle;
        } else {
            const double angle = direction->currentData().toDouble();
            if (angle == 0.0) request.direction = jsonv2::JsonBatchNodeDirection::Forward;
            else if (angle == 180.0) request.direction = jsonv2::JsonBatchNodeDirection::Backward;
            else if (angle == 90.0) request.direction = jsonv2::JsonBatchNodeDirection::Left;
            else if (angle == -90.0) request.direction = jsonv2::JsonBatchNodeDirection::Right;
            else if (angle == 45.0) request.direction = jsonv2::JsonBatchNodeDirection::ForwardLeft;
            else if (angle == -45.0) request.direction = jsonv2::JsonBatchNodeDirection::ForwardRight;
            else if (angle == 135.0) request.direction = jsonv2::JsonBatchNodeDirection::BackwardLeft;
            else request.direction = jsonv2::JsonBatchNodeDirection::BackwardRight;
        }
        return jsonv2::generateJsonBatchNodePoses(request, positions, quaternions, baseDescription);
    };

    auto refreshPreview = [calculate, vehicleRadio, stationRadio, station, vehiclePose,
                           stationPose, previewText, showMapPreview, buttons, this]() {
        QVector<jsonv2::JsonPoint> positions;
        QVector<jsonv2::JsonQuaternion> quaternions;
        QString description;
        const bool valid = calculate(&positions, &quaternions, &description);
        vehiclePose->setText(vehicleRadio->isChecked() ? description :
                             QStringLiteral("车辆位姿: 未作为当前基准"));
        const jsonv2::JsonNode* selectedStation = service_.node(station->currentData().toString());
        QString stationDescription = QStringLiteral("当前楼层没有可用站点");
        if (selectedStation) {
            const double stationYaw = jsonv2::jsonQuaternionYaw(selectedStation->quaternion);
            stationDescription = QStringLiteral("X: %1, Y: %2, Z: %3, Yaw: %4 deg, Q: [%5, %6, %7, %8]")
                .arg(selectedStation->position.x, 0, 'f', 3)
                .arg(selectedStation->position.y, 0, 'f', 3)
                .arg(selectedStation->position.z, 0, 'f', 3)
                .arg(stationYaw * 180.0 / M_PI, 0, 'f', 1)
                .arg(selectedStation->quaternion.x, 0, 'f', 3)
                .arg(selectedStation->quaternion.y, 0, 'f', 3)
                .arg(selectedStation->quaternion.z, 0, 'f', 3)
                .arg(selectedStation->quaternion.w, 0, 'f', 3);
        }
        stationPose->setText(stationDescription);
        const QString poseStyle = valid ? QStringLiteral("color: #70c070;")
                                        : QStringLiteral("color: #e07070;");
        if (vehicleRadio->isChecked()) vehiclePose->setStyleSheet(poseStyle);
        stationPose->setStyleSheet(stationRadio->isChecked() ? poseStyle :
                                   QStringLiteral("color: #aaaaaa;"));
        station->setEnabled(stationRadio->isChecked() && station->count() > 0);
        stationPose->setEnabled(stationRadio->isChecked() && station->count() > 0);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
        QStringList lines;
        if (valid) {
            const int visibleCount = std::min(positions.size(), 6);
            for (int index = 0; index < visibleCount; ++index) {
                lines.push_back(QStringLiteral("站点 %1: (%2, %3, %4)")
                    .arg(index + 1)
                    .arg(positions.at(index).x, 0, 'f', 3)
                    .arg(positions.at(index).y, 0, 'f', 3)
                    .arg(positions.at(index).z, 0, 'f', 3));
            }
            if (positions.size() > visibleCount) {
                lines.push_back(QStringLiteral("... 共 %1 个站点").arg(positions.size()));
            }
        } else {
            lines.push_back(QStringLiteral("请选择有效的基准位姿。"));
        }
        previewText->setText(lines.join(QLatin1Char('\n')));
        markerPublisher_->setBatchPreview(
            valid && showMapPreview->isChecked() ? positions : QVector<jsonv2::JsonPoint>(),
            valid && showMapPreview->isChecked() ? quaternions : QVector<jsonv2::JsonQuaternion>());
    };

    auto* previewDebounce = new QTimer(&dialog);
    previewDebounce->setSingleShot(true);
    previewDebounce->setInterval(50);
    connect(previewDebounce, &QTimer::timeout, &dialog, refreshPreview);
    auto schedulePreview = [previewDebounce]() { previewDebounce->start(); };
    connect(vehicleRadio, &QRadioButton::toggled, &dialog,
            [schedulePreview](bool) { schedulePreview(); });
    connect(stationRadio, &QRadioButton::toggled, &dialog,
            [schedulePreview](bool) { schedulePreview(); });
    connect(station, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog,
            [schedulePreview](int) { schedulePreview(); });
    connect(count, QOverload<int>::of(&QSpinBox::valueChanged), &dialog,
            [schedulePreview](int) { schedulePreview(); });
    connect(distance, QOverload<double>::of(&QDoubleSpinBox::valueChanged), &dialog,
            [schedulePreview](double) { schedulePreview(); });
    connect(direction, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog,
            [direction, customAngle, schedulePreview](int) {
        customAngle->setEnabled(!direction->currentData().isValid());
        schedulePreview();
    });
    connect(customAngle, QOverload<double>::of(&QDoubleSpinBox::valueChanged), &dialog,
            [schedulePreview](double) { schedulePreview(); });
    connect(alignWithBase, &QCheckBox::toggled, &dialog,
            [schedulePreview](bool) { schedulePreview(); });
    connect(showMapPreview, &QCheckBox::toggled, &dialog,
            [schedulePreview](bool) { schedulePreview(); });

    auto* vehicleRefresh = new QTimer(&dialog);
    vehicleRefresh->setInterval(250);
    connect(vehicleRefresh, &QTimer::timeout, &dialog, [vehicleRadio, schedulePreview]() {
        if (vehicleRadio->isChecked()) schedulePreview();
    });
    if (station->count() == 0) stationRadio->setEnabled(false);
    vehicleRefresh->start();
    refreshPreview();

    const QSize dialogSize = dialog.sizeHint().expandedTo(dialog.minimumSize());
    const QPoint dialogTopLeft = mapToGlobal(rect().center()) -
        QPoint(dialogSize.width() / 2, dialogSize.height() / 2);
    const int result = DialogPresenter::execDetachedAt(&dialog, this, dialogTopLeft);
    markerPublisher_->setBatchPreview();
    if (result != QDialog::Accepted) return;

    QVector<jsonv2::JsonPoint> positions;
    QVector<jsonv2::JsonQuaternion> quaternions;
    QString baseDescription;
    if (!calculate(&positions, &quaternions, &baseDescription)) {
        QMessageBox::warning(this, QStringLiteral("批量添加失败"),
                             QStringLiteral("基准位姿已失效，请重新打开批量添加窗口。"));
        return;
    }
    QStringList ids;
    if (!service_.addNodes(floor, positions, quaternions, &ids)) return;
    setSelectedNodes(ids);
}

QStringList JsonEditorWidget::parseStationIdInput(const QString& text) {
    return station_align::parseNodeIds(text);
}

bool JsonEditorWidget::alignStations(const QString& referenceNodeId,
                                     const QStringList& stationIds,
                                     jsonv2::JsonBatchNodeDirection direction,
                                     double customAngleDegrees,
                                     QString* errorMessage,
                                     bool alignEnabled, bool uniformSpacing,
                                     double intervalMeters) {
    if (alignEnabled && uniformSpacing) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "只允许一次操作：请仅启用对齐或统一间隔中的一项。");
        }
        return false;
    }
    if (!workspace_.hasDocument()) {
        if (errorMessage) *errorMessage = QStringLiteral("尚未打开 JSON 地图。");
        return false;
    }
    commitPendingNodeTransform();
    if (groupRotateActive_) commitGroupRotate();

    const StationAlignPlan plan = buildStationAlignPlan(
        service_.document(), referenceNodeId, stationIds, direction, customAngleDegrees,
        alignEnabled, uniformSpacing, intervalMeters);
    if (!plan.ok) {
        if (errorMessage) *errorMessage = plan.error;
        return false;
    }
    if (!commitStationAlignPlan(&service_, plan)) {
        if (errorMessage) *errorMessage = QStringLiteral("提交对齐结果失败。");
        return false;
    }
    if (markerPublisher_) markerPublisher_->publish();
    if (layoutManager_ && layoutManager_->logWidget()) {
        layoutManager_->logWidget()->log(
            ELogOperation::OTHER,
            QStringLiteral("对齐 JSON 站点（基准 %1）").arg(plan.referenceId),
            QStringLiteral("移动 %1 个站点，方向角 %2°%3")
                .arg(plan.changedCount)
                .arg(plan.lineAngleRadians * 180.0 / station_align::kPi, 0, 'f', 1)
                .arg(plan.spacingEnabled
                         ? QStringLiteral("，统一间隔 %1 m")
                               .arg(plan.intervalMeters, 0, 'f', 2)
                         : (plan.spacingFallback
                                ? QStringLiteral("，已按固定间隔 %1 m 重排")
                                      .arg(plan.intervalMeters, 0, 'f', 2)
                                : (plan.transposed
                                       ? QStringLiteral("，已按原间距转为横向排布")
                                       : QString()))));
    }
    return true;
}

bool JsonEditorWidget::alignStationsByInput(const QString& referenceNodeId,
                                            const QString& stationIdsText,
                                            jsonv2::JsonBatchNodeDirection direction,
                                            double customAngleDegrees,
                                            QString* errorMessage,
                                            bool alignEnabled, bool uniformSpacing,
                                            double intervalMeters) {
    return alignStations(referenceNodeId, parseStationIdInput(stationIdsText),
                         direction, customAngleDegrees, errorMessage,
                         alignEnabled, uniformSpacing, intervalMeters);
}

void JsonEditorWidget::openStationAlignDialog() {
    if (!workspace_.hasDocument()) {
        if (layoutManager_ && layoutManager_->logWidget()) {
            layoutManager_->logWidget()->log(
                ELogOperation::OTHER, QStringLiteral("对齐站点"),
                QStringLiteral("尚未打开 JSON 地图"));
        }
        return;
    }
    commitPendingNodeTransform();
    if (groupRotateActive_) commitGroupRotate();

    StationAlignDialog dialog(
        &service_, service_.document(), selectedNodeIds_,
        [this](const StationAlignPlan& plan, QString* error) {
            if (!commitStationAlignPlan(&service_, plan)) {
                if (error) *error = QStringLiteral("提交对齐结果失败。");
                return false;
            }
            if (markerPublisher_) markerPublisher_->publish();
            if (layoutManager_ && layoutManager_->logWidget()) {
                layoutManager_->logWidget()->log(
                    ELogOperation::OTHER,
                    QStringLiteral("对齐 JSON 站点（基准 %1）").arg(plan.referenceId),
                    QStringLiteral("移动 %1 个站点，方向角 %2°%3")
                        .arg(plan.changedCount)
                        .arg(plan.lineAngleRadians * 180.0 / station_align::kPi, 0, 'f', 1)
                        .arg(plan.spacingEnabled
                                 ? QStringLiteral("，统一间隔 %1 m")
                                       .arg(plan.intervalMeters, 0, 'f', 2)
                                 : (plan.spacingFallback
                                        ? QStringLiteral("，已按固定间隔 %1 m 重排")
                                              .arg(plan.intervalMeters, 0, 'f', 2)
                                        : (plan.transposed
                                               ? QStringLiteral("，已按原间距转为横向排布")
                                               : QString()))));
            }
            return true;
        },
        this);

    const QSize dialogSize = dialog.sizeHint().expandedTo(dialog.minimumSize());
    DialogPresenter::execDetachedAt(&dialog, this,
                                    pathEditDialogPosition(this, dialogSize));
}

void JsonEditorWidget::openZoneStationDialog() {
    if (!zoneStationDialog_) {
        zoneStationDialog_ = new ZoneStationDialog(this);
        connect(zoneStationDialog_, &ZoneStationDialog::highlightChanged,
                this, &JsonEditorWidget::applyZoneHighlightSelection);
    }

    reloadZoneStationDialog();
    if (!zoneStationDialog_->isVisible()) {
        const QRect available = QGuiApplication::primaryScreen()
            ? QGuiApplication::primaryScreen()->availableGeometry()
            : QRect(0, 0, 1280, 800);
        const QPoint parentTopLeft = mapToGlobal(QPoint(0, 0));
        int x = parentTopLeft.x() + width() - zoneStationDialog_->width() - 24;
        int y = parentTopLeft.y() + 80;
        x = std::max(available.left(),
                     std::min(x, available.right() - zoneStationDialog_->width() + 1));
        y = std::max(available.top(),
                     std::min(y, available.bottom() - zoneStationDialog_->height() + 1));
        zoneStationDialog_->move(x, y);
    }
    zoneStationDialog_->show();
    zoneStationDialog_->raise();
    zoneStationDialog_->activateWindow();
}

void JsonEditorWidget::reloadZoneStationDialog() {
    if (!zoneStationDialog_) return;
    const int floor = floorCombo_ ? floorCombo_->currentData().toInt() : 1;
    zoneStationDialog_->setStations(zoneStationRows(floor), floor);
}

void JsonEditorWidget::applyZoneHighlightSelection(bool enabled,
                                                   const QStringList& stationIds) {
    zoneHighlightNodeIds_.clear();
    if (enabled && zoneStationDialog_ && zoneStationDialog_->isVisible() && isEnabled()) {
        QSet<QString> seen;
        for (const QString& id : stationIds) {
            if (id.isEmpty() || seen.contains(id)) continue;
            seen.insert(id);
            zoneHighlightNodeIds_.push_back(id);
        }
    }
    zoneFlashPhase_ = true;
    if (zoneFlashTimer_) {
        if (zoneStationDialog_ && zoneStationDialog_->isVisible() &&
            isEnabled() && !zoneHighlightNodeIds_.isEmpty()) {
            if (!zoneFlashTimer_->isActive()) zoneFlashTimer_->start();
        } else {
            zoneFlashTimer_->stop();
        }
    }
    refreshZoneHighlight();
}

void JsonEditorWidget::refreshZoneHighlight() {
    if (!markerPublisher_) return;
    if (!zoneStationDialog_ || !zoneStationDialog_->isVisible() ||
        !isEnabled() || zoneHighlightNodeIds_.isEmpty()) {
        markerPublisher_->setZoneHighlight({}, false, QColor(QStringLiteral("#ff0000")),
                                            0.0f, 0.192);
        if (zoneFlashTimer_) zoneFlashTimer_->stop();
        return;
    }

    QSet<QString> selected;
    for (const QString& id : zoneHighlightNodeIds_) selected.insert(id);
    QVector<jsonv2::JsonPoint> positions;
    const int floor = floorCombo_ ? floorCombo_->currentData().toInt() : 1;
    for (const ZoneHighlightStation& station : zoneHighlightStations(floor)) {
        if (!selected.contains(station.id)) continue;
        positions.push_back({station.x, station.y, station.z});
    }
    const QColor color(QStringLiteral("#ff0000"));
    markerPublisher_->setZoneHighlight(positions, zoneFlashPhase_,
                                       color, 1.0f, 0.7);
    if (zoneFlashTimer_) {
        if (positions.isEmpty()) {
            zoneFlashTimer_->stop();
        } else if (!zoneFlashTimer_->isActive()) {
            zoneFlashTimer_->start();
        }
    }
}

void JsonEditorWidget::showInitPoseDialog() { showNdtInitPoseDialog(this); }

void JsonEditorWidget::showVehicleInfo() {
    geometry_msgs::Pose pose;
    if (!vehiclePoseProvider_->pose(&pose)) {
        QMessageBox::information(this, QStringLiteral("车体实时信息"),
                                 QStringLiteral("尚未收到 /current_pose 数据。"));
        return;
    }
    const double yaw = std::atan2(
        2.0 * (pose.orientation.w * pose.orientation.z +
               pose.orientation.x * pose.orientation.y),
        1.0 - 2.0 * (pose.orientation.y * pose.orientation.y +
                     pose.orientation.z * pose.orientation.z)) * 180.0 / M_PI;
    QMessageBox::information(
        this, QStringLiteral("车体实时信息"),
        QStringLiteral("位置: (%1, %2, %3)\n航向: %4 deg\n四元数: (%5, %6, %7, %8)")
            .arg(pose.position.x, 0, 'f', 3).arg(pose.position.y, 0, 'f', 3)
            .arg(pose.position.z, 0, 'f', 3).arg(yaw, 0, 'f', 1)
            .arg(pose.orientation.x, 0, 'f', 4).arg(pose.orientation.y, 0, 'f', 4)
            .arg(pose.orientation.z, 0, 'f', 4).arg(pose.orientation.w, 0, 'f', 4));
}

void JsonEditorWidget::addNodeAt(const QPointF& world) {
    const int floor = floorCombo_->currentData().toInt();
    double z = 0.0;
    for (const jsonv2::JsonNode& existing : service_.document().nodes) {
        if (existing.floor == floor) {
            z = existing.position.z;
            break;
        }
    }
    QString id;
    if (!service_.addNode(floor, {world.x(), world.y(), z}, &id)) return;
    setSelectedNodes(QStringList{id});
}

namespace {

// 同端点存在多条路线时，优先选中真正带数据的那一条，避免编辑后把属性丢失。
// 曲线边单独占一个更高的层级：编辑曲线时不应改到同端点的直线路线。
int curveEdgeAttributeScore(const jsonv2::JsonEdge& edge) {
    int score = 0;
    if (edge.curve && edge.curve->controlPoints.size() == 2) score += 100;
    if (!edge.name.isEmpty()) score += 4;
    if (!edge.extensions.isEmpty()) score += 3;
    for (const QString& type : edge.types) {
        if (type != QLatin1String("standard")) {
            score += 2;
            break;
        }
    }
    if (edge.avoidance) score += 1;
    if (edge.rotationAllowed.has_value()) score += 1;
    if (edge.maxAcceleration) score += 1;
    if (edge.maxDeceleration) score += 1;
    if (edge.maxLoad) score += 1;
    if (!edge.allowedVehicles.isEmpty()) score += 1;
    if (edge.perception) score += 1;
    if (std::abs(edge.maxSpeed - jsonv2::kDefaultJsonEdgeMaxSpeed) > 1e-9) score += 1;
    return score;
}

QVector<jsonv2::JsonPoint> reversedCurvePoints(const QVector<jsonv2::JsonPoint>& points) {
    QVector<jsonv2::JsonPoint> reversed;
    reversed.reserve(points.size());
    for (int index = points.size() - 1; index >= 0; --index) reversed.push_back(points.at(index));
    return reversed;
}

void syncReverseCurve(jsonv2::JsonEdge& edge, const jsonv2::JsonCurve& source) {
    jsonv2::JsonCurve curve = edge.curve.value_or(jsonv2::JsonCurve());
    curve.sampleDistance = source.sampleDistance;
    curve.controlPoints = reversedCurvePoints(source.controlPoints);
    edge.curve = curve;
}

constexpr double kCurveCompareTolerance = 1e-4;

bool curveMatchesReversed(const jsonv2::JsonCurve& curve, const jsonv2::JsonCurve& reversed) {
    if (curve.controlPoints.size() != reversed.controlPoints.size()) return false;
    if (std::abs(curve.sampleDistance - reversed.sampleDistance) > kCurveCompareTolerance)
        return false;
    const QVector<jsonv2::JsonPoint> mirrored = reversedCurvePoints(curve.controlPoints);
    for (int index = 0; index < mirrored.size(); ++index) {
        const jsonv2::JsonPoint& lhs = mirrored.at(index);
        const jsonv2::JsonPoint& rhs = reversed.controlPoints.at(index);
        if (std::abs(lhs.x - rhs.x) > kCurveCompareTolerance ||
            std::abs(lhs.y - rhs.y) > kCurveCompareTolerance ||
            std::abs(lhs.z - rhs.z) > kCurveCompareTolerance) {
            return false;
        }
    }
    return true;
}

}  // namespace

int JsonEditorWidget::pairedReverseEdgeRow(const jsonv2::JsonMapDocument& document,
                                           int edgeRow) const {
    if (edgeRow < 0 || edgeRow >= document.edges.size()) return -1;
    const jsonv2::JsonEdge& edge = document.edges.at(edgeRow);
    if (edge.direction != QLatin1String("ONE")) return -1;
    const bool targetHasCurve = edge.curve && edge.curve->controlPoints.size() == 2;
    int mirroredRow = -1;
    int straightRow = -1;
    for (int row = 0; row < document.edges.size(); ++row) {
        if (row == edgeRow) continue;
        const jsonv2::JsonEdge& candidate = document.edges.at(row);
        if (candidate.direction != QLatin1String("ONE")) continue;
        if (candidate.from != edge.to || candidate.to != edge.from) continue;
        const bool candidateHasCurve =
            candidate.curve && candidate.curve->controlPoints.size() == 2;
        if (!candidateHasCurve) {
            if (straightRow < 0) straightRow = row;
            continue;
        }
        // 已经同步过的成对曲线继续一起编辑；真正独立的曲线保持不动。
        if (targetHasCurve && curveMatchesReversed(*edge.curve, *candidate.curve) &&
            mirroredRow < 0) {
            mirroredRow = row;
        }
    }
    return mirroredRow >= 0 ? mirroredRow : straightRow;
}

int JsonEditorWidget::resolveCurveTargetRow(const jsonv2::JsonMapDocument& document,
                                            const QString& from, const QString& to,
                                            int floor) const {
    if (from.isEmpty() || to.isEmpty() || from == to) return -1;
    int bestRow = -1;
    int bestScore = std::numeric_limits<int>::min();
    for (int row = 0; row < document.edges.size(); ++row) {
        const jsonv2::JsonEdge& edge = document.edges.at(row);
        const bool sameRoute = (edge.from == from && edge.to == to) ||
            (edge.direction == QLatin1String("BOTH") && edge.from == to && edge.to == from);
        if (!sameRoute) continue;
        const jsonv2::JsonNode* fromNode = document.node(edge.from);
        const jsonv2::JsonNode* toNode = document.node(edge.to);
        if (!fromNode || !toNode || fromNode->floor != floor || toNode->floor != floor)
            continue;
        const int score = curveEdgeAttributeScore(edge);
        if (score > bestScore) {
            bestScore = score;
            bestRow = row;
        }
    }
    return bestRow;
}

void JsonEditorWidget::loadCurveEditorControls(bool resetControlPoints) {
    const jsonv2::JsonNode* start = curveEditBase_.node(curveEditTemplate_.from);
    const jsonv2::JsonNode* end = curveEditBase_.node(curveEditTemplate_.to);
    if (!start || !end) return;

    const bool hasStoredControls = curveEditTemplate_.curve &&
        curveEditTemplate_.curve->controlPoints.size() == 2;
    if (hasStoredControls && !resetControlPoints) {
        const auto& controls = curveEditTemplate_.curve->controlPoints;
        curveCp1X_->setValue(controls.at(0).x);
        curveCp1Y_->setValue(controls.at(0).y);
        curveCp2X_->setValue(controls.at(1).x);
        curveCp2Y_->setValue(controls.at(1).y);
        curveSampleDistance_->setValue(curveEditTemplate_.curve->sampleDistance);
        return;
    }

    curveSampleDistance_->setValue(jsonv2::JsonCurve().sampleDistance);
    QPointF control1;
    QPointF control2;
    const bool fitted = curveFitNodeIds_.size() > 2 &&
        jsonv2::fitCurveControls(curveEditBase_, curveFitNodeIds_, &control1, &control2);
    if (!fitted) {
        jsonv2::defaultCurveControls(
            QPointF(start->position.x, start->position.y),
            QPointF(end->position.x, end->position.y), &control1, &control2);
    }
    curveCp1X_->setValue(control1.x());
    curveCp1Y_->setValue(control1.y());
    curveCp2X_->setValue(control2.x());
    curveCp2Y_->setValue(control2.y());
}

void JsonEditorWidget::applyCurveEditorTarget(const QString& fromId, const QString& toId,
                                              const QStringList& fitNodeIds) {
    if (fromId.isEmpty() || toId.isEmpty() || fromId == toId) return;
    const bool previousUpdating = curvePanelUpdating_;
    curvePanelUpdating_ = true;

    const int floor = floorCombo_->currentData().toInt();
    // 3 个及以上节点是多段折线拟合：必须走“新建 + 折叠”流程，
    // 不能因为首尾之间恰好已有一条边就改成原地编辑那一条。
    const bool fitting = fitNodeIds.size() > 2;
    const int row = fitting ? -1 : resolveCurveTargetRow(curveEditBase_, fromId, toId, floor);
    const bool keepNewDirection = curveEditRow_ < 0 && curveFitNodeIds_.size() == 2;
    curveSyncReverse_->setChecked(false);
    curveSyncReverse_->setVisible(row >= 0 && pairedReverseEdgeRow(curveEditBase_, row) >= 0);
    curveDirectionCombo_->setEnabled(row < 0 && !fitting);
    curveConfirmBtn_->setText(row >= 0 ? QStringLiteral("保存修改") : QStringLiteral("添加曲线"));
    if (row >= 0) {
        curveEditRow_ = row;
        curveEditTemplate_ = curveEditBase_.edges.at(row);
        // 端点回填为已保存的顺序，保证控制点与该方向一致。
        curveFitNodeIds_ = QStringList{curveEditTemplate_.from, curveEditTemplate_.to};
        activeCurveEdge_ = row;
        curveFromCombo_->setCurrentIndex(curveFromCombo_->findData(curveEditTemplate_.from));
        curveToCombo_->setCurrentIndex(curveToCombo_->findData(curveEditTemplate_.to));
        curveDirectionCombo_->setCurrentIndex(curveDirectionCombo_->findData(curveEditTemplate_.direction));
        loadCurveEditorControls(false);
        curvePanelUpdating_ = previousUpdating;
        return;
    }

    curveEditRow_ = -1;
    curveFitNodeIds_ = fitNodeIds;
    curveEditTemplate_ = jsonv2::JsonEdge();
    curveEditTemplate_.direction = keepNewDirection && !fitting
        ? curveDirectionCombo_->currentData().toString() : QStringLiteral("BOTH");
    if (fitting) {
        jsonv2::inheritCurveEdgeProperties(curveEditBase_, fitNodeIds, &curveEditTemplate_);
    } else if (!jsonv2::JsonMapService::canAppendEdge(curveEditBase_, fromId, toId,
                                                    QStringLiteral("BOTH"))) {
        // 该站点对只缺当前方向，默认新增独立的单向曲线。
        curveEditTemplate_.direction = QStringLiteral("ONE");
    }
    curveEditTemplate_.from = fromId;
    curveEditTemplate_.to = toId;
    curveEditTemplate_.id = service_.nextEdgeId();
    curveEditTemplate_.curve = jsonv2::JsonCurve();
    activeCurveEdge_ = curveEditBase_.edges.size();
    curveFromCombo_->setCurrentIndex(curveFromCombo_->findData(fromId));
    curveToCombo_->setCurrentIndex(curveToCombo_->findData(toId));
    curveDirectionCombo_->setCurrentIndex(curveDirectionCombo_->findData(curveEditTemplate_.direction));
    loadCurveEditorControls(true);
    curvePanelUpdating_ = previousUpdating;
}

void JsonEditorWidget::showCurveEditor() {
    commitPendingNodeTransform();
    const bool wasVisible = curvePanel_->isVisible();
    if (wasVisible && selectedNodeIds_.isEmpty()) {
        curvePanel_->raise();
        return;
    }

    const auto& document = workspace_.document();
    const int currentFloor = floorCombo_->currentData().toInt();
    QStringList selected;
    for (const QString& id : selectedNodeIds_) {
        const auto* node = document.node(id);
        if (node && node->floor == currentFloor) selected.push_back(id);
    }
    if (selected.size() < 2) {
        QMessageBox::information(this, QStringLiteral("曲线路径"),
                                 QStringLiteral("请先在当前楼层选择至少两个站点。"));
        return;
    }

    const QStringList selectedOrder = selected.size() == 2 && !selectionFromBox_
        ? selected : jsonv2::orderCurveNodesForFitting(document, selected);
    if (wasVisible && curveFitNodeIds_ == selectedOrder && curveFromCombo_->count() == selected.size()) {
        curvePanel_->raise();
        return;
    }

    curveEditBase_ = document;
    curveEditRow_ = -1;
    curveEditTemplate_ = jsonv2::JsonEdge();
    curveFitNodeIds_.clear();

    curvePanelUpdating_ = true;
    curveFromCombo_->clear();
    curveToCombo_->clear();
    for (const QString& id : selectedOrder) {
        curveFromCombo_->addItem(id, id);
        curveToCombo_->addItem(id, id);
    }
    curvePanelUpdating_ = false;

    applyCurveEditorTarget(selectedOrder.front(), selectedOrder.back(), selectedOrder);

    if (!wasVisible) {
        curvePanel_->show();
        curvePanel_->move(72, 82);
    }
    curvePanel_->raise();
    QStringList hiddenNodes;
    for (int index = 1; index + 1 < curveFitNodeIds_.size(); ++index)
        hiddenNodes.push_back(curveFitNodeIds_.at(index));
    markerPublisher_->setSelectedNodes(QStringList());
    markerPublisher_->setVirtualPath();
    markerPublisher_->setCurveHiddenNodes(hiddenNodes);
    markerPublisher_->setAvoidancePreview();
    selectedNodeIds_.clear();
    virtualNodeOrder_.clear();
    updateCurveEditorPreview(false);
    if (layoutManager_ && layoutManager_->logWidget()) {
        layoutManager_->logWidget()->log(
            ELogOperation::OTHER, QStringLiteral("进入 JSON 曲线编辑"),
            QStringLiteral("拟合%1个节点，隐藏%2个中间节点；CP1=(%3, %4)，CP2=(%5, %6)")
                .arg(curveFitNodeIds_.size())
                .arg(hiddenNodes.size())
                .arg(curveCp1X_->value(), 0, 'f', 3)
                .arg(curveCp1Y_->value(), 0, 'f', 3)
                .arg(curveCp2X_->value(), 0, 'f', 3)
                .arg(curveCp2Y_->value(), 0, 'f', 3));
    }
}

jsonv2::JsonCurve JsonEditorWidget::curveFromEditor(const jsonv2::JsonNode& start,
                                                    const jsonv2::JsonNode& end) const {
    jsonv2::JsonCurve curve = curveEditTemplate_.curve.value_or(jsonv2::JsonCurve());
    curve.sampleDistance = curveSampleDistance_->value();
    const bool keepControlHeights = curveEditRow_ >= 0 && curve.controlPoints.size() == 2;
    const double deltaZ = end.position.z - start.position.z;
    const double firstZ = keepControlHeights ? curve.controlPoints.at(0).z
        : start.position.z + deltaZ / 3.0;
    const double secondZ = keepControlHeights ? curve.controlPoints.at(1).z
        : start.position.z + 2.0 * deltaZ / 3.0;
    curve.controlPoints = {{curveCp1X_->value(), curveCp1Y_->value(), firstZ},
                           {curveCp2X_->value(), curveCp2Y_->value(), secondZ}};
    return curve;
}

void JsonEditorWidget::updateCurveEditorPreview(bool resetControlPoints) {
    if (curvePanelUpdating_ || !curvePanel_ || !curvePanel_->isVisible()) return;
    const QString displayedFrom = curveFromCombo_->currentData().toString();
    const QString displayedTo = curveToCombo_->currentData().toString();
    const jsonv2::JsonNode* first = curveEditBase_.node(displayedFrom);
    const jsonv2::JsonNode* second = curveEditBase_.node(displayedTo);
    if (!first || !second || displayedFrom == displayedTo) return;

    if (resetControlPoints) {
        curvePanelUpdating_ = true;
        QPointF control1;
        QPointF control2;
        jsonv2::defaultCurveControls(
            QPointF(first->position.x, first->position.y),
            QPointF(second->position.x, second->position.y),
            &control1, &control2);
        curveCp1X_->setValue(control1.x());
        curveCp1Y_->setValue(control1.y());
        curveCp2X_->setValue(control2.x());
        curveCp2Y_->setValue(control2.y());
        curvePanelUpdating_ = false;
    }

    jsonv2::JsonEdge edge = curveEditTemplate_;
    edge.from = displayedFrom;
    edge.to = displayedTo;
    edge.direction = curveDirectionCombo_->currentData().toString();
    const jsonv2::JsonCurve curve = curveFromEditor(*first, *second);
    updateCurveEditorInfo(first->position, curve.controlPoints.at(0), curve.controlPoints.at(1),
                           second->position);
    edge.curve = curve;

    jsonv2::JsonMapDocument preview = curveEditBase_;
    const int previewRow = curveEditRow_ >= 0 ? curveEditRow_ : preview.edges.size();
    if (curveEditRow_ >= 0) preview.edges[previewRow] = edge;
    else preview.edges.push_back(edge);
    const int reverseRow = curveSyncReverse_->isChecked()
        ? pairedReverseEdgeRow(curveEditBase_, curveEditRow_) : -1;
    if (reverseRow >= 0) syncReverseCurve(preview.edges[reverseRow], curve);
    activeCurveEdge_ = previewRow;
    // 每次从编辑基线生成预览，新路径只在预览副本里追加一次。
    service_.previewDocument(preview);
    markerPublisher_->setActiveCurveEdge(activeCurveEdge_, reverseRow);
    canvas_->setCurveControlModeActive(true);
}

void JsonEditorWidget::optimizeCurveEditorControls() {
    if (!curvePanel_ || !curvePanel_->isVisible()) return;
    const QString fromId = curveFromCombo_->currentData().toString();
    const QString toId = curveToCombo_->currentData().toString();
    const jsonv2::JsonNode* start = curveEditBase_.node(fromId);
    const jsonv2::JsonNode* end = curveEditBase_.node(toId);
    if (!start || !end || fromId == toId) return;

    const double dx = end->position.x - start->position.x;
    const double dy = end->position.y - start->position.y;
    const double routeLength = std::sqrt(dx * dx + dy * dy);
    const double handleLength = routeLength / 2.0;
    QPointF control1(start->position.x + dx * 0.3,
                     start->position.y + dy * 0.3);
    QPointF control2(end->position.x - dx * 0.3,
                     end->position.y - dy * 0.3);

    // 框选序列的第二个和倒数第二个节点属于曲线内部，不能被误选为外部前驱/后继。
    QString startInsideId = toId;
    QString endInsideId = fromId;
    if (curveFitNodeIds_.size() >= 2) {
        if (curveFitNodeIds_.front() == fromId && curveFitNodeIds_.back() == toId) {
            startInsideId = curveFitNodeIds_.at(1);
            endInsideId = curveFitNodeIds_.at(curveFitNodeIds_.size() - 2);
        } else if (curveFitNodeIds_.front() == toId && curveFitNodeIds_.back() == fromId) {
            startInsideId = curveFitNodeIds_.at(curveFitNodeIds_.size() - 2);
            endInsideId = curveFitNodeIds_.at(1);
        }
    }
    const jsonv2::JsonNode* startInside = curveEditBase_.node(startInsideId);
    const jsonv2::JsonNode* endInside = curveEditBase_.node(endInsideId);

    const jsonv2::JsonNode* previous = nullptr;
    const jsonv2::JsonNode* next = nullptr;
    double previousDistance = std::numeric_limits<double>::max();
    double nextDistance = std::numeric_limits<double>::max();
    double previousScore = -std::numeric_limits<double>::max();
    double nextScore = -std::numeric_limits<double>::max();

    auto considerPrevious = [&](const QString& candidateId) {
        if (candidateId.isEmpty() || candidateId == fromId || candidateId == toId ||
            candidateId == startInsideId) return;
        const jsonv2::JsonNode* candidate = curveEditBase_.node(candidateId);
        if (!candidate) return;
        const double vx = start->position.x - candidate->position.x;
        const double vy = start->position.y - candidate->position.y;
        const double distance = std::sqrt(vx * vx + vy * vy);
        if (distance <= 1e-6) return;

        double score = 0.0;
        if (startInside) {
            const double ix = startInside->position.x - start->position.x;
            const double iy = startInside->position.y - start->position.y;
            const double insideDistance = std::sqrt(ix * ix + iy * iy);
            if (insideDistance > 1e-6)
                score = (vx * ix + vy * iy) / (distance * insideDistance);
        }
        if (score > previousScore + 1e-9 ||
            (std::abs(score - previousScore) <= 1e-9 && distance < previousDistance)) {
            previous = candidate;
            previousDistance = distance;
            previousScore = score;
        }
    };

    auto considerNext = [&](const QString& candidateId) {
        if (candidateId.isEmpty() || candidateId == fromId || candidateId == toId ||
            candidateId == endInsideId) return;
        const jsonv2::JsonNode* candidate = curveEditBase_.node(candidateId);
        if (!candidate) return;
        const double vx = candidate->position.x - end->position.x;
        const double vy = candidate->position.y - end->position.y;
        const double distance = std::sqrt(vx * vx + vy * vy);
        if (distance <= 1e-6) return;

        double score = 0.0;
        if (endInside) {
            const double ix = end->position.x - endInside->position.x;
            const double iy = end->position.y - endInside->position.y;
            const double insideDistance = std::sqrt(ix * ix + iy * iy);
            if (insideDistance > 1e-6)
                score = (ix * vx + iy * vy) / (insideDistance * distance);
        }
        if (score > nextScore + 1e-9 ||
            (std::abs(score - nextScore) <= 1e-9 && distance < nextDistance)) {
            next = candidate;
            nextDistance = distance;
            nextScore = score;
        }
    };

    for (const jsonv2::JsonEdge& edge : curveEditBase_.edges) {
        QString previousCandidateId;
        if (edge.to == fromId) previousCandidateId = edge.from;
        else if (edge.direction == QStringLiteral("BOTH") &&
                 edge.from == fromId) previousCandidateId = edge.to;
        considerPrevious(previousCandidateId);

        QString nextCandidateId;
        if (edge.from == toId) nextCandidateId = edge.to;
        else if (edge.direction == QStringLiteral("BOTH") &&
                 edge.to == toId) nextCandidateId = edge.from;
        considerNext(nextCandidateId);
    }

    QPointF startTangent(dx, dy);
    if (previous && previousDistance > 1e-6) {
        startTangent = QPointF(start->position.x - previous->position.x,
                               start->position.y - previous->position.y);
    } else if (startInside) {
        startTangent = QPointF(startInside->position.x - start->position.x,
                               startInside->position.y - start->position.y);
    }
    const double startTangentLength = std::sqrt(
        startTangent.x() * startTangent.x() + startTangent.y() * startTangent.y());
    if (startTangentLength > 1e-6) {
        control1 = QPointF(start->position.x + startTangent.x() / startTangentLength * handleLength,
                           start->position.y + startTangent.y() / startTangentLength * handleLength);
    }

    QPointF endTangent(dx, dy);
    if (next && nextDistance > 1e-6) {
        endTangent = QPointF(next->position.x - end->position.x,
                             next->position.y - end->position.y);
    } else if (endInside) {
        endTangent = QPointF(end->position.x - endInside->position.x,
                             end->position.y - endInside->position.y);
    }
    const double endTangentLength = std::sqrt(
        endTangent.x() * endTangent.x() + endTangent.y() * endTangent.y());
    if (endTangentLength > 1e-6) {
        control2 = QPointF(end->position.x - endTangent.x() / endTangentLength * handleLength,
                           end->position.y - endTangent.y() / endTangentLength * handleLength);
    }

    const QString previousId = previous ? previous->id : QStringLiteral("<none>");
    const QString nextId = next ? next->id : QStringLiteral("<none>");
    const double cp1x = control1.x() - start->position.x;
    const double cp1y = control1.y() - start->position.y;
    const double prevx = startTangent.x();
    const double prevy = startTangent.y();
    const double cp2x = end->position.x - control2.x();
    const double cp2y = end->position.y - control2.y();
    const double nextx = endTangent.x();
    const double nexty = endTangent.y();
    const double cp1Cross = prevx * cp1y - prevy * cp1x;
    const double cp2Cross = nextx * cp2y - nexty * cp2x;
    const double cp1Dot = prevx * cp1x + prevy * cp1y;
    const double cp2Dot = nextx * cp2x + nexty * cp2y;
    ROS_INFO("JsonEditorWidget::optimizeCurveEditorControls: from=%s(%.3f, %.3f) to=%s(%.3f, %.3f) "
             "inside=%s/%s previous=%s(%.3f, %.3f) next=%s(%.3f, %.3f)",
             fromId.toStdString().c_str(), start->position.x, start->position.y,
             toId.toStdString().c_str(), end->position.x, end->position.y,
             startInsideId.toStdString().c_str(), endInsideId.toStdString().c_str(),
             previousId.toStdString().c_str(), previous ? previous->position.x : 0.0,
             previous ? previous->position.y : 0.0,
             nextId.toStdString().c_str(), next ? next->position.x : 0.0,
             next ? next->position.y : 0.0);
    ROS_INFO("JsonEditorWidget::optimizeCurveEditorControls: CP1=(%.3f, %.3f) CP2=(%.3f, %.3f) "
             "cp1Cross=%.6f cp1Dot=%.6f cp2Cross=%.6f cp2Dot=%.6f "
             "scores=%.6f/%.6f routeLength=%.3f",
             control1.x(), control1.y(), control2.x(), control2.y(),
             cp1Cross, cp1Dot, cp2Cross, cp2Dot,
             previousScore, nextScore, routeLength);

    curvePanelUpdating_ = true;
    curveCp1X_->setValue(control1.x());
    curveCp1Y_->setValue(control1.y());
    curveCp2X_->setValue(control2.x());
    curveCp2Y_->setValue(control2.y());
    curvePanelUpdating_ = false;
    updateCurveEditorPreview(false);
}

void JsonEditorWidget::updateCurveEditorInfo(
    const jsonv2::JsonPoint& start, const jsonv2::JsonPoint& control1,
    const jsonv2::JsonPoint& control2, const jsonv2::JsonPoint& end) {
    if (!curveSampleCountLabel_ || !curveLengthLabel_) return;
    auto pointAt = [&](double t) {
        const double u = 1.0 - t;
        return jsonv2::JsonPoint{
            u*u*u*start.x + 3.0*u*u*t*control1.x + 3.0*u*t*t*control2.x + t*t*t*end.x,
            u*u*u*start.y + 3.0*u*u*t*control1.y + 3.0*u*t*t*control2.y + t*t*t*end.y,
            u*u*u*start.z + 3.0*u*u*t*control1.z + 3.0*u*t*t*control2.z + t*t*t*end.z};
    };
    double length = 0.0;
    jsonv2::JsonPoint previous = start;
    for (int i = 1; i <= 100; ++i) {
        const jsonv2::JsonPoint current = pointAt(static_cast<double>(i) / 100.0);
        const double dx = current.x - previous.x;
        const double dy = current.y - previous.y;
        const double dz = current.z - previous.z;
        length += std::sqrt(dx * dx + dy * dy + dz * dz);
        previous = current;
    }
    const int samples = std::max(2, static_cast<int>(
        std::ceil(length / std::max(0.01, curveSampleDistance_->value()))) + 1);
    curveSampleCountLabel_->setText(QStringLiteral("预览采样点数: %1").arg(samples));
    curveLengthLabel_->setText(QStringLiteral("曲线长度: %1 m").arg(length, 0, 'f', 2));
}

bool JsonEditorWidget::commitCurveEditor() {
    if (!curvePanel_ || !curvePanel_->isVisible()) return true;
    const QString fromId = curveFromCombo_->currentData().toString();
    const QString toId = curveToCombo_->currentData().toString();
    if (fromId.isEmpty() || toId.isEmpty() || fromId == toId) {
        QMessageBox::information(this, QStringLiteral("曲线端点无效"),
                                 QStringLiteral("起点和终点不能相同。"));
        return false;
    }
    // 提交基线取工作区文档：service 文档可能还包含未确认的预览边，
    // 直接把预览写回会产生第二条同端点路线。
    jsonv2::JsonMapDocument finalDocument = workspace_.document();
    const jsonv2::JsonNode* startNode = finalDocument.node(fromId);
    const jsonv2::JsonNode* endNode = finalDocument.node(toId);
    if (!startNode || !endNode) {
        QMessageBox::information(this, QStringLiteral("曲线端点无效"),
                                 QStringLiteral("起点或终点站点不存在。"));
        return false;
    }

    const bool editing = curveEditRow_ >= 0;
    const bool fitting = curveFitNodeIds_.size() > 2;
    const QString direction = curveDirectionCombo_->currentData().toString();
    int targetRow = -1;
    if (editing) {
        for (int row = 0; row < finalDocument.edges.size(); ++row) {
            const auto& edge = finalDocument.edges.at(row);
            if (edge.id == curveEditTemplate_.id && edge.from == fromId && edge.to == toId &&
                edge.direction == direction) {
                targetRow = row;
                break;
            }
        }
        if (targetRow < 0) {
            QMessageBox::warning(this, QStringLiteral("曲线路径已变化"),
                                 QStringLiteral("请取消并重新打开曲线面板。"));
            return false;
        }
    } else if (!fitting && !jsonv2::JsonMapService::canAppendEdge(finalDocument, fromId, toId, direction)) {
        QMessageBox::warning(this, QStringLiteral("曲线创建失败"),
                             QStringLiteral("所选通行方向与现有路径冲突，请检查已有路径和通行方向。"));
        return false;
    }

    const jsonv2::JsonCurve curve = curveFromEditor(*startNode, *endNode);
    const int removedMiddleCount = std::max(0, curveFitNodeIds_.size() - 2);
    bool replacedRoute = false;
    QString commandText;
    if (editing) {
        if (curveSyncReverse_->isChecked()) {
            const int reverseRow = pairedReverseEdgeRow(finalDocument, targetRow);
            const int previewReverseRow = pairedReverseEdgeRow(curveEditBase_, curveEditRow_);
            if (reverseRow < 0 || previewReverseRow < 0 ||
                finalDocument.edges.at(reverseRow).id != curveEditBase_.edges.at(previewReverseRow).id) {
                QMessageBox::warning(this, QStringLiteral("反向路径已变化"),
                                     QStringLiteral("请取消同步或重新打开曲线面板。"));
                return false;
            }
            syncReverseCurve(finalDocument.edges[reverseRow], curve);
        }
        finalDocument.edges[targetRow].curve = curve;
        commandText = QStringLiteral("修改 JSON 贝塞尔曲线");
    } else {
        jsonv2::JsonEdge created = curveEditTemplate_;
        const auto idInUse = [&finalDocument](const jsonv2::JsonEdgeId& id) {
            for (const jsonv2::JsonEdge& edge : finalDocument.edges) {
                if (edge.id == id) return true;
            }
            return false;
        };
        if (idInUse(created.id)) {
            qint64 maximum = -1;
            for (const jsonv2::JsonEdge& edge : finalDocument.edges) {
                if (std::holds_alternative<qint64>(edge.id))
                    maximum = std::max(maximum, std::get<qint64>(edge.id));
            }
            created.id = maximum + 1;
        }
        created.from = fromId;
        created.to = toId;
        created.direction = direction;
        created.curve = curve;
        finalDocument.edges.push_back(created);
        // 只有多节点拟合才需要把中间的折线节点折叠成一条曲线。
        if (fitting) {
            replacedRoute = jsonv2::collapseNodeSequenceToCurve(
                &finalDocument, curveFitNodeIds_, finalDocument.edges.size() - 1, nullptr);
            if (!replacedRoute) {
                QMessageBox::warning(this, QStringLiteral("曲线创建失败"),
                                     QStringLiteral("无法将选中路径替换为曲线。"));
                return false;
            }
        }
        commandText = replacedRoute
            ? (removedMiddleCount > 0
                ? QStringLiteral("创建 JSON 贝塞尔曲线并删除 %1 个中间节点")
                      .arg(removedMiddleCount)
                : QStringLiteral("创建 JSON 贝塞尔曲线并替换直线路径"))
            : QStringLiteral("创建 JSON 贝塞尔曲线");
    }

    curvePanel_->hide();
    markerPublisher_->setCurveHiddenNodes(QStringList());
    curveFitNodeIds_.clear();
    activeCurveEdge_ = -1;
    draggingCurveControl_ = -1;
    curveDragChanged_ = false;
    curveEditRow_ = -1;
    curveEditTemplate_ = jsonv2::JsonEdge();
    curveEditBase_ = jsonv2::JsonMapDocument();
    canvas_->setCurveControlDragActive(false);
    canvas_->setCurveControlModeActive(false);
    markerPublisher_->setActiveCurveEdge(-1);
    service_.applyDocument(finalDocument, commandText);
    // The complete rebuild clears the latched straight-path markers immediately.
    markerPublisher_->publish();
    return true;
}

void JsonEditorWidget::cancelCurveEditor() {
    if (!curvePanel_ || !curvePanel_->isVisible()) return;
    curvePanel_->hide();
    curveFitNodeIds_.clear();
    curveEditRow_ = -1;
    curveEditTemplate_ = jsonv2::JsonEdge();
    activeCurveEdge_ = -1;
    draggingCurveControl_ = -1;
    curveDragChanged_ = false;
    canvas_->setCurveControlDragActive(false);
    canvas_->setCurveControlModeActive(false);
    markerPublisher_->setActiveCurveEdge(-1);
    markerPublisher_->setCurveHiddenNodes(QStringList());
    markerPublisher_->setVirtualPath();
    // 放弃曲线预览：service 恢复为工作区文档（与打开面板前的编辑内容一致）。
    service_.previewDocument(workspace_.document());
    curveEditBase_ = jsonv2::JsonMapDocument();
    // Flush the restored map and preview deletions before any queued preview update.
    markerPublisher_->publish();
}

void JsonEditorWidget::showAddEdgeDialog(bool curve) {
    if (curve) {
        showCurveEditor();
        return;
    }
    if (service_.document().nodes.size() < 2) {
        QMessageBox::information(this, curve ? QStringLiteral("创建曲线")
                                             : QStringLiteral("创建路径"),
                                 QStringLiteral("至少需要两个站点。"));
        return;
    }
    auto* dialog = new QDialog(canvasRoot_);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QStringLiteral("添加路径"));
    dialog->setWindowFlags(Qt::Dialog | Qt::WindowStaysOnTopHint |
                           Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    dialog->setModal(false);
    dialog->setMinimumWidth(430);
    dialog->setSizeGripEnabled(true);
    auto* layout = new QVBoxLayout(dialog);
    layout->setSpacing(10);

    auto* stationGroup = new QGroupBox(QStringLiteral("站点选择"), dialog);
    auto* stationLayout = new QGridLayout(stationGroup);
    auto* from = new QComboBox(dialog);
    auto* to = new QComboBox(dialog);
    for (const jsonv2::JsonNode& node : service_.document().nodes) {
        const QString label = node.name.isEmpty()
            ? node.id : QStringLiteral("%1 (%2)").arg(node.id, node.name);
        from->addItem(label, node.id);
        to->addItem(label, node.id);
    }
    const QStringList orderedSelection = orderedVirtualNodes();
    if (orderedSelection.size() >= 2) {
        from->setCurrentIndex(from->findData(orderedSelection.front()));
        to->setCurrentIndex(to->findData(orderedSelection.back()));
    } else {
        to->setCurrentIndex(1);
    }
    auto* fromPosition = new QLabel(dialog);
    auto* toPosition = new QLabel(dialog);
    stationLayout->addWidget(new QLabel(QStringLiteral("起点站点ID:"), stationGroup), 0, 0);
    stationLayout->addWidget(from, 0, 1);
    stationLayout->addWidget(fromPosition, 0, 2);
    stationLayout->addWidget(new QLabel(QStringLiteral("终点站点ID:"), stationGroup), 1, 0);
    stationLayout->addWidget(to, 1, 1);
    stationLayout->addWidget(toPosition, 1, 2);
    layout->addWidget(stationGroup);

    auto* protocolGroup = new QGroupBox(QStringLiteral("JSON V2 路径属性"), dialog);
    auto* protocolLayout = new QFormLayout(protocolGroup);
    auto* direction = new QComboBox(protocolGroup);
    direction->addItem(QStringLiteral("ONE（按起点到终点单向通行）"),
                       QStringLiteral("ONE"));
    direction->addItem(QStringLiteral("BOTH（双向通行）"),
                       QStringLiteral("BOTH"));
    auto* edgeTypes = createEdgeTypeSelector(dialog, QStringList{QStringLiteral("standard")});
    protocolLayout->addRow(QStringLiteral("direction"), direction);
    protocolLayout->addRow(QStringLiteral("type"), edgeTypes);
    layout->addWidget(protocolGroup);

    auto* status = new QLabel(dialog);
    status->setWordWrap(true);
    layout->addWidget(status);

    auto* buttonLayout = new QHBoxLayout();
    buttonLayout->addStretch();
    auto* confirm = new QPushButton(QStringLiteral("确认"), dialog);
    auto* cancel = new QPushButton(QStringLiteral("取消"), dialog);
    confirm->setDefault(true);
    buttonLayout->addWidget(confirm);
    buttonLayout->addWidget(cancel);
    layout->addLayout(buttonLayout);

    auto validate = [this, from, to, fromPosition, toPosition, direction,
                     edgeTypes, status, confirm]() {
        const QString fromId = from->currentData().toString();
        const QString toId = to->currentData().toString();
        const jsonv2::JsonNode* fromNode = service_.node(fromId);
        const jsonv2::JsonNode* toNode = service_.node(toId);
        fromPosition->setText(fromNode
            ? QStringLiteral("位置: (%1, %2)").arg(fromNode->position.x, 0, 'f', 1)
                                                .arg(fromNode->position.y, 0, 'f', 1)
            : QStringLiteral("位置: 不存在"));
        toPosition->setText(toNode
            ? QStringLiteral("位置: (%1, %2)").arg(toNode->position.x, 0, 'f', 1)
                                              .arg(toNode->position.y, 0, 'f', 1)
            : QStringLiteral("位置: 不存在"));
        const bool endpointsValid = fromNode && toNode && fromId != toId;
        const bool typesValid = !checkedEdgeTypes(edgeTypes).isEmpty();
        bool forwardExists = false;
        bool reverseExists = false;
        bool bothExists = false;
        for (const jsonv2::JsonEdge& edge : service_.document().edges) {
            const bool same = edge.from == fromId && edge.to == toId;
            const bool reverse = edge.from == toId && edge.to == fromId;
            if (!same && !reverse) continue;
            if (edge.direction == QStringLiteral("BOTH")) bothExists = true;
            else if (same) forwardExists = true;
            else reverseExists = true;
        }
        bool pathAvailable = true;
        QString message;
        if (!endpointsValid) {
            message = fromId == toId ? QStringLiteral("起点和终点不能相同")
                                     : QStringLiteral("请选择有效的起点和终点站点");
        } else if (!typesValid) {
            message = QStringLiteral("至少选择一种路径类型");
        } else if (direction->currentData().toString() == QStringLiteral("BOTH")) {
            pathAvailable = !bothExists && !(forwardExists && reverseExists);
            message = pathAvailable
                ? ((forwardExists || reverseExists)
                    ? QStringLiteral("将现有单向路径补全为双向路径")
                    : QStringLiteral("可以添加双向路径 %1↔%2").arg(fromId, toId))
                : QStringLiteral("双向路径 %1↔%2 已存在").arg(fromId, toId);
        } else {
            const bool requestedExists = bothExists || forwardExists;
            pathAvailable = !requestedExists;
            message = requestedExists
                ? QStringLiteral("路径 %1→%2 已存在").arg(fromId, toId)
                : QStringLiteral("可以添加路径 %1→%2").arg(fromId, toId);
        }
        const bool valid = endpointsValid && typesValid && pathAvailable;
        status->setText(message);
        status->setStyleSheet(valid ? QStringLiteral("color: #70c070;")
                                    : QStringLiteral("color: #e07070;"));
        confirm->setEnabled(valid);
    };
    connect(from, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog,
            [validate](int) { validate(); });
    connect(to, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog,
            [validate](int) { validate(); });
    connect(direction, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog,
            [validate](int) { validate(); });
    for (QCheckBox* typeOption : edgeTypes->findChildren<QCheckBox*>()) {
        connect(typeOption, &QCheckBox::toggled, dialog,
                [validate](bool) { validate(); });
    }
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(confirm, &QPushButton::clicked, dialog,
            [this, dialog, from, to, direction, edgeTypes]() {
        const QString fromId = from->currentData().toString();
        const QString toId = to->currentData().toString();
        const QString requestedDirection = direction->currentData().toString();
        const QStringList types = checkedEdgeTypes(edgeTypes);
        if (!confirmBidirectionalCurveCompletion({fromId, toId}, requestedDirection, dialog)) return;
        if (!service_.createEdge(fromId, toId, requestedDirection, false, nullptr, types)) {
            QMessageBox::warning(dialog, QStringLiteral("添加失败"),
                                 QStringLiteral("路径已存在或当前地图不可写。"));
            return;
        }
        activeCurveEdge_ = -1;
        markerPublisher_->setActiveCurveEdge(-1);
        canvas_->setCurveControlModeActive(false);
        setSelectedNodes(QStringList());
        dialog->accept();
    });
    validate();
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void JsonEditorWidget::createEdgeFromSelection(bool curve) {
    if (selectedNodeIds_.size() != 2) {
        QMessageBox::information(this, curve ? QStringLiteral("创建曲线") : QStringLiteral("创建路径"),
                                 QStringLiteral("请先单击或 Ctrl 框选两个站点。"));
        return;
    }
    int row = -1;
    if (!service_.createEdge(selectedNodeIds_.at(0), selectedNodeIds_.at(1),
                             curve ? QStringLiteral("BOTH") : QStringLiteral("ONE"),
                             curve, &row)) return;
    activeCurveEdge_ = curve ? row : -1;
    markerPublisher_->setActiveCurveEdge(activeCurveEdge_);
    canvas_->setCurveControlModeActive(curve);
    setSelectedNodes(QStringList());
}

void JsonEditorWidget::beginBoxSelection(const QPoint& screen) {
    boxSelecting_ = true;
    boxStart_ = boxCurrent_ = screen;
    setSelectedNodes(QStringList());
}

void JsonEditorWidget::updateBoxSelection(const QPoint& screen) {
    if (!boxSelecting_) return;
    boxCurrent_ = screen;
}

void JsonEditorWidget::finishBoxSelection() {
    if (!boxSelecting_) return;
    boxSelecting_ = false;
    const QPolygonF polygon = canvas_->screenRectToMap(boxStart_, boxCurrent_);
    QStringList selected;
    const int floor = floorCombo_->currentData().toInt();
    for (const jsonv2::JsonNode& node : service_.document().nodes) {
        if (node.floor != floor) continue;
        const double x = node.position.x;
        const double y = node.position.y;
        if (mapSelectionContains(polygon, QPointF(x, y))) {
            selected.push_back(node.id);
        }
    }
    setSelectedNodes(selected);
    selectionFromBox_ = true;
}

void JsonEditorWidget::beginCurveControlDrag(const QPointF& world) {
    commitPendingNodeTransform();
    if (activeCurveEdge_ < 0) return;
    const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
    if (activeCurveEdge_ >= edges.size() || !edges.at(activeCurveEdge_).curve ||
        edges.at(activeCurveEdge_).curve->controlPoints.size() != 2) return;
    const QVector<jsonv2::JsonPoint>& controls = edges.at(activeCurveEdge_).curve->controlPoints;
    int nearest = -1;
    double nearestDistance = 0.5;
    for (int i = 0; i < 2; ++i) {
        const jsonv2::JsonPoint& control = controls.at(i);
        const double dx = control.x - world.x();
        const double dy = control.y - world.y();
        const double distance = std::sqrt(dx*dx + dy*dy);
        if (distance <= nearestDistance) {
            nearest = i;
            nearestDistance = distance;
        }
    }
    if (nearest < 0) return;
    draggingCurveControl_ = nearest;
    curveDragBefore_ = service_.document();
    curveDragChanged_ = false;
    canvas_->setCurveControlDragActive(true);
    if (layoutManager_ && layoutManager_->logWidget()) {
        layoutManager_->logWidget()->log(
            ELogOperation::OTHER,
            QStringLiteral("开始拖拽 JSON 曲线控制点 CP%1").arg(nearest + 1),
            QStringLiteral("命中位置=(%1, %2)")
                .arg(world.x(), 0, 'f', 3).arg(world.y(), 0, 'f', 3));
    }
}

void JsonEditorWidget::updateCurveControlDrag(const QPointF& world) {
    if (draggingCurveControl_ < 0 || activeCurveEdge_ < 0) return;
    const jsonv2::JsonEdge& edge = service_.document().edges.at(activeCurveEdge_);
    if (!edge.curve || draggingCurveControl_ >= edge.curve->controlPoints.size()) return;
    jsonv2::JsonPoint point = edge.curve->controlPoints.at(draggingCurveControl_);
    point.x = world.x();
    point.y = world.y();
    service_.setCurveControl(activeCurveEdge_, draggingCurveControl_, point, true);
    curveDragChanged_ = true;
}

void JsonEditorWidget::finishCurveControlDrag() {
    if (draggingCurveControl_ < 0) return;
    draggingCurveControl_ = -1;
    canvas_->setCurveControlDragActive(false);
    if (!curveDragChanged_) return;
    const jsonv2::JsonMapDocument finalDocument = service_.document();
    if (curvePanel_ && curvePanel_->isVisible() && activeCurveEdge_ >= 0 &&
        activeCurveEdge_ < finalDocument.edges.size()) {
        const auto& controls = finalDocument.edges.at(activeCurveEdge_).curve->controlPoints;
        curvePanelUpdating_ = true;
        curveCp1X_->setValue(controls.at(0).x);
        curveCp1Y_->setValue(controls.at(0).y);
        curveCp2X_->setValue(controls.at(1).x);
        curveCp2Y_->setValue(controls.at(1).y);
        curvePanelUpdating_ = false;
        updateCurveEditorPreview(false);
    } else {
        service_.commitPreviewEdge(activeCurveEdge_,
                                   QStringLiteral("拖动 JSON 贝塞尔控制点"));
    }
    curveDragChanged_ = false;
}

void JsonEditorWidget::deleteSelectedNodes() {
    if (selectedNodeIds_.isEmpty()) return;
    if (QMessageBox::question(this, QStringLiteral("删除站点"),
                              QStringLiteral("删除所选 %1 个站点及其路径、属性和区域引用？")
                                  .arg(selectedNodeIds_.size()),
                              QMessageBox::Yes | QMessageBox::Cancel,
                              QMessageBox::Cancel) != QMessageBox::Yes) return;
    service_.deleteNodes(selectedNodeIds_);
    activeCurveEdge_ = -1;
    canvas_->setCurveControlModeActive(false);
    markerPublisher_->setActiveCurveEdge(-1);
    setSelectedNodes(QStringList());
}

void JsonEditorWidget::moveSelectedNodes(double dx, double dy) {
    moveSelectedNodes3d(dx, dy, 0.0);
}

QVector<int> JsonEditorWidget::associatedEdgeIndices(
    const QStringList& nodeIds, bool requireBothEndpoints) const {
    QSet<QString> selected;
    for (const QString& id : nodeIds) selected.insert(id);
    QVector<int> result;
    const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
    for (int index = 0; index < edges.size(); ++index) {
        const jsonv2::JsonEdge& edge = edges.at(index);
        const bool fromSelected = selected.contains(edge.from);
        const bool toSelected = selected.contains(edge.to);
        if (requireBothEndpoints ? (fromSelected && toSelected)
                                 : (fromSelected || toSelected)) {
            result.push_back(index);
        }
    }
    return result;
}

QString JsonEditorWidget::edgeMenuText(int edgeIndex) const {
    if (edgeIndex < 0 || edgeIndex >= service_.document().edges.size()) return QString();
    const jsonv2::JsonEdge& edge = service_.document().edges.at(edgeIndex);
    const QJsonValue id = jsonv2::JsonMapCodec::encodeEdge(edge).value(QStringLiteral("id"));
    const QString idText = id.isString() ? id.toString() : QString::number(id.toInt());
    const QString kind = edge.curve ? QStringLiteral("曲线") : QStringLiteral("直线");
    return QStringLiteral("%1 -> %2  [%3, %4, %5]")
        .arg(edge.from, edge.to, idText, kind, edge.direction);
}

bool JsonEditorWidget::promptDuplicateEdgeCleanup(QString* remainingMessage) {
    if (service_.edgeConflicts().isEmpty()) return false;

    auto describe = [this](int index) {
        const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
        if (index < 0 || index >= edges.size()) return QString();
        const jsonv2::JsonEdge& edge = edges.at(index);
        return QStringLiteral("ID %1    %2 -> %3    %4    maxSpeed %5    %6")
            .arg(jsonv2::edgeIdText(edge.id), edge.from, edge.to, edge.direction)
            .arg(edge.maxSpeed, 0, 'f', 2)
            .arg(edge.curve ? QStringLiteral("曲线") : QStringLiteral("直线"));
    };
    auto collectGroups = [this, &describe]() {
        QVector<JsonDuplicateEdgeGroup> groups;
        int edgeCount = 0;
        for (const jsonv2::JsonEdgeConflict& conflict : service_.edgeConflicts()) {
            JsonDuplicateEdgeGroup group;
            group.title = conflict.message;
            for (int index : conflict.edgeIndices) {
                JsonDuplicateEdgeEntry entry;
                entry.index = index;
                entry.label = describe(index);
                group.entries.push_back(entry);
                ++edgeCount;
            }
            if (!group.entries.isEmpty()) groups.push_back(group);
        }
        return qMakePair(groups, edgeCount);
    };

    JsonDuplicateEdgeDialog dialog(this);
    bool deletedAny = false;
    auto refresh = [this, &dialog, &collectGroups]() {
        const auto groups = collectGroups();
        dialog.setSummary(QStringLiteral("共 %1 处重复路径，涉及 %2 条路径。")
                              .arg(groups.first.size())
                              .arg(groups.second));
        dialog.setGroups(groups.first);
    };
    refresh();

    connect(&dialog, &JsonDuplicateEdgeDialog::deleteRequested, this,
            [this, &dialog, &collectGroups, &refresh, &deletedAny](
                const QVector<int>& checked) {
                if (checked.isEmpty()) return;

                bool removesWholeGroup = false;
                for (const JsonDuplicateEdgeGroup& group : collectGroups().first) {
                    bool allChecked = !group.entries.isEmpty();
                    for (const JsonDuplicateEdgeEntry& entry : group.entries) {
                        if (!checked.contains(entry.index)) {
                            allChecked = false;
                            break;
                        }
                    }
                    if (allChecked) {
                        removesWholeGroup = true;
                        break;
                    }
                }
                QString question = QStringLiteral("确认删除 %1 条路径？").arg(checked.size());
                if (removesWholeGroup)
                    question += QStringLiteral(
                        "\n注意：某组重复路径将被整组删除，该端点对将不再连通。");
                if (QMessageBox::question(
                        this, QStringLiteral("删除路径"), question,
                        QMessageBox::Yes | QMessageBox::Cancel,
                        QMessageBox::Cancel) != QMessageBox::Yes) return;
                if (!service_.deleteEdges(checked)) {
                    QMessageBox::warning(this, QStringLiteral("删除失败"),
                                         QStringLiteral("当前地图不可编辑，无法删除路径。"));
                    return;
                }
                deletedAny = true;
                activeCurveEdge_ = -1;
                canvas_->setCurveControlModeActive(false);
                markerPublisher_->setActiveCurveEdge(-1);
                if (service_.edgeConflicts().isEmpty()) {
                    QMessageBox::information(
                        this, QStringLiteral("重复路径已清理"),
                        QStringLiteral("重复路径已全部删除，请重新应用要修改的属性。"));
                    dialog.accept();
                    return;
                }
                refresh();
                dialog.setSummary(QStringLiteral("仍有 %1 处重复路径，涉及 %2 条路径。请继续勾选。")
                                      .arg(collectGroups().first.size())
                                      .arg(collectGroups().second));
            });

    const QSize dialogSize = dialog.size().expandedTo(
        dialog.sizeHint().expandedTo(dialog.minimumSize()));
    DialogPresenter::execDetachedAt(&dialog, this, pathEditDialogPosition(this, dialogSize));

    if (remainingMessage)
        *remainingMessage = service_.edgeConflicts().isEmpty()
            ? QString() : service_.edgeConflictSummary();
    return deletedAny;
}

void JsonEditorWidget::logHistoricalEdgeConflicts() {
    const int count = service_.edgeConflicts().size();
    if (count <= 0) return;
    if (!layoutManager_ || !layoutManager_->logWidget()) return;
    // The log panel renders details as HTML and station names come from map data.
    layoutManager_->logWidget()->log(
        ELogOperation::PATH_MODIFY,
        QStringLiteral("路径仍存在历史重复 %1 处").arg(count),
        QStringLiteral("%1 | 本次编辑已按所选范围校验通过，需要时可删除重复路径消除告警")
            .arg(service_.edgeConflictStationSummary().toHtmlEscaped()));
}

void JsonEditorWidget::reportEdgeApplyFailure(const QString& title, const QString& error) {
    const QString message = error.isEmpty() ? QStringLiteral("无法应用路径属性。") : error;
    const bool topologyFailure =
        message.startsWith(QStringLiteral("双向路径不能与同端点的其他路径并存")) ||
        message.startsWith(QStringLiteral("同一方向只能存在一条单向路径"));
    if (!topologyFailure || service_.edgeConflicts().isEmpty()) {
        showPathValidationWarning(this, title, message);
        return;
    }

    QString remaining;
    const bool deleted = promptDuplicateEdgeCleanup(&remaining);
    if (!deleted) {
        showPathValidationWarning(this, title, message);
        return;
    }
    if (remaining.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("重复路径已清理"),
                                 QStringLiteral("重复路径已全部删除，请重新应用要修改的属性。"));
    } else {
        QMessageBox::information(this, QStringLiteral("仍有重复路径"),
                                 QStringLiteral("已删除勾选的路径，但仍存在重复路径：\n%1")
                                     .arg(remaining));
    }
}

void JsonEditorWidget::showBatchEdgeEditDialog(const QVector<int>& edgeIndices,
                                               const QString& scopeLabel) {
    if (edgeIndices.isEmpty()) return;

    QVector<int> validIndices;
    for (int index : edgeIndices) {
        if (index >= 0 && index < service_.document().edges.size() &&
            !validIndices.contains(index)) validIndices.push_back(index);
    }
    if (validIndices.isEmpty()) return;

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("批量修改路径属性"));
    dialog.resize(760, 720);
    auto* layout = new QVBoxLayout(&dialog);

    auto* scope = new QLabel(
        QStringLiteral("范围：%1（%2 条）。路径 ID、方向和端点均以列表中的记录为准。")
            .arg(scopeLabel).arg(validIndices.size()), &dialog);
    scope->setWordWrap(true);
    layout->addWidget(scope);

    auto* filterRow = new QWidget(&dialog);
    auto* filterLayout = new QHBoxLayout(filterRow);
    filterLayout->setContentsMargins(0, 0, 0, 0);
    filterLayout->addWidget(new QLabel(QStringLiteral("方向筛选："), filterRow));
    auto* directionFilter = new QComboBox(filterRow);
    directionFilter->addItem(QStringLiteral("全部方向"), static_cast<int>(EdgeSideFilter::All));
    directionFilter->addItem(QStringLiteral("左侧"), static_cast<int>(EdgeSideFilter::Left));
    directionFilter->addItem(QStringLiteral("右侧"), static_cast<int>(EdgeSideFilter::Right));
    directionFilter->setMinimumWidth(140);
    filterLayout->addWidget(directionFilter);
    filterLayout->addStretch(1);
    layout->addWidget(filterRow);

    auto* bidirectionalHint = new QLabel(&dialog);
    bidirectionalHint->setWordWrap(true);
    bidirectionalHint->setStyleSheet(QStringLiteral("color: #b8d8ff;"));
    bidirectionalHint->setVisible(false);
    layout->addWidget(bidirectionalHint);

    auto* pathList = new QListWidget(&dialog);
    pathList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    pathList->setMaximumHeight(250);

    auto* selectionSummary = new QLabel(&dialog);
    selectionSummary->setText(QStringLiteral("已选择 0 条路径"));
    selectionSummary->setStyleSheet(QStringLiteral(
        "QLabel { color: #ffffff; background: #304b66; border: 1px solid #78b7ee; "
        "border-radius: 3px; padding: 5px 9px; font-weight: bold; }"));
    layout->addWidget(selectionSummary);
    layout->addWidget(pathList);

    auto* editor = new JsonBatchEdgePropertyEditor(&dialog);
    layout->addWidget(editor, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    layout->addWidget(buttons);

    auto findEdgeIndex = [this](const QString& idKey) {
        const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
        for (int index = 0; index < edges.size(); ++index) {
            if (edgeIdKey(edges.at(index).id) == idKey) return index;
        }
        return -1;
    };
    auto loadCurrentEdge = [this, pathList, editor, findEdgeIndex]() {
        QListWidgetItem* item = pathList->currentItem();
        if (!item) {
            return;
        }
        const int index = findEdgeIndex(item->data(Qt::UserRole).toString());
        if (index < 0) {
            return;
        }
        const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
        item->setText(QStringLiteral("%1  type=[%2], maxSpeed=%3")
                          .arg(edgeMenuText(index), edges.at(index).types.join(QStringLiteral(", ")))
                          .arg(edges.at(index).maxSpeed, 0, 'f', 2));
        editor->setReference(jsonv2::JsonMapCodec::encodeEdge(edges.at(index)),
                             edgeMenuText(index));
    };
    auto updateSelectionSummary = [pathList, selectionSummary]() {
        selectionSummary->setText(QStringLiteral("已选择 %1 条路径").arg(pathList->selectedItems().size()));
    };
    auto rebuildPathList = [this, pathList, loadCurrentEdge, findEdgeIndex,
                            updateSelectionSummary](
                               const QVector<jsonv2::JsonEdgeId>& edgeIds,
                               const QSet<QString>& selectedIds, const QString& currentId) {
        const QSignalBlocker blocker(pathList);
        pathList->clear();
        int currentRow = -1;
        for (const jsonv2::JsonEdgeId& id : edgeIds) {
            const int index = findEdgeIndex(edgeIdKey(id));
            if (index < 0) continue;
            const jsonv2::JsonEdge& edge = service_.document().edges.at(index);
            auto* item = new QListWidgetItem(
                QStringLiteral("%1  type=[%2], maxSpeed=%3")
                    .arg(edgeMenuText(index), edge.types.join(QStringLiteral(", ")))
                    .arg(edge.maxSpeed, 0, 'f', 2),
                pathList);
            item->setData(Qt::UserRole, edgeIdKey(edge.id));
            item->setSelected(selectedIds.contains(edgeIdKey(edge.id)));
            if (edgeIdKey(edge.id) == currentId) currentRow = pathList->count() - 1;
        }
        if (currentRow >= 0) {
            pathList->setCurrentRow(currentRow, QItemSelectionModel::NoUpdate);
        }
        updateSelectionSummary();
        loadCurrentEdge();
    };

    auto allIds = std::make_shared<QVector<jsonv2::JsonEdgeId>>();
    allIds->reserve(validIndices.size());
    for (int index : validIndices) allIds->push_back(service_.document().edges.at(index).id);
    const EdgeGeometryAnchor referenceAnchor = edgeGeometryAnchor(
        service_.document(), service_.document().edges.at(validIndices.front()));
    auto updateBidirectionalHint = [this, allIds, findEdgeIndex, bidirectionalHint]() {
        QStringList labels;
        for (const jsonv2::JsonEdgeId& id : *allIds) {
            const int index = findEdgeIndex(edgeIdKey(id));
            if (index < 0) continue;
            if (service_.document().edges.at(index).direction == QStringLiteral("BOTH"))
                labels.push_back(edgeMenuText(index));
        }
        if (labels.isEmpty()) {
            bidirectionalHint->clear();
            bidirectionalHint->setVisible(false);
            return;
        }
        bidirectionalHint->setText(
            QStringLiteral("双向路径（同时计入左侧和右侧）：%1")
                .arg(labels.join(QStringLiteral("；"))));
        bidirectionalHint->setVisible(true);
    };
    updateBidirectionalHint();
    auto currentSideFilter = [directionFilter]() {
        return static_cast<EdgeSideFilter>(directionFilter->currentData().toInt());
    };
    auto visibleIdsForFilter = [this, allIds, referenceAnchor, findEdgeIndex](
                                   EdgeSideFilter filter) {
        QVector<jsonv2::JsonEdgeId> visible;
        for (const jsonv2::JsonEdgeId& id : *allIds) {
            const int index = findEdgeIndex(edgeIdKey(id));
            if (index < 0) continue;
            const jsonv2::JsonEdge& edge = service_.document().edges.at(index);
            const EdgeSideCategory category =
                classifyEdgeSide(service_.document(), edge, referenceAnchor);
            if (edgeMatchesSideFilter(category, filter)) visible.push_back(id);
        }
        return visible;
    };
    const QVector<jsonv2::JsonEdgeId> initialVisibleIds =
        visibleIdsForFilter(EdgeSideFilter::All);
    QSet<QString> initialSelection;
    for (const jsonv2::JsonEdgeId& id : initialVisibleIds) initialSelection.insert(edgeIdKey(id));
    rebuildPathList(initialVisibleIds, initialSelection,
                    edgeIdKey(initialVisibleIds.front()));
    connect(pathList, &QListWidget::itemSelectionChanged, &dialog,
            updateSelectionSummary);

    editor->setApplyCallback([this, pathList, scope, scopeLabel, findEdgeIndex, rebuildPathList,
                              allIds, currentSideFilter, visibleIdsForFilter,
                              updateBidirectionalHint](
                                 const jsonv2::JsonEdgePatch& patch) {
        QVector<int> selectedIndices;
        QSet<int> seen;
        QSet<QString> selectedBefore;
        for (QListWidgetItem* item : pathList->selectedItems()) {
            selectedBefore.insert(item->data(Qt::UserRole).toString());
            const int index = findEdgeIndex(item->data(Qt::UserRole).toString());
            if (index >= 0 && !seen.contains(index)) {
                seen.insert(index);
                selectedIndices.push_back(index);
            }
        }
        if (selectedIndices.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("路径属性无效"),
                                 QStringLiteral("请至少选择一条路径。"));
            return false;
        }
        QString error;
        jsonv2::JsonEdgePatchResult patchResult;
        const bool applied = service_.patchEdges(
            selectedIndices, patch, QStringLiteral("批量修改 JSON 路径属性"), &error,
            &patchResult);
        if (!applied) {
            reportEdgeApplyFailure(QStringLiteral("路径属性无效"),
                                   error.isEmpty() ? QStringLiteral("无法应用选中路径属性。")
                                                   : error);
        } else {
            if (patchResult.splitCount > 0) {
                for (const jsonv2::JsonEdgeId& id : patchResult.createdEdgeIds) {
                    if (!allIds->contains(id)) allIds->push_back(id);
                }
            }
            updateBidirectionalHint();
            const QVector<jsonv2::JsonEdgeId> visibleIds =
                visibleIdsForFilter(currentSideFilter());
            QSet<QString> visibleKeys;
            for (const jsonv2::JsonEdgeId& id : visibleIds) visibleKeys.insert(edgeIdKey(id));
            QSet<QString> selectedIds;
            for (const QString& id : selectedBefore) {
                if (visibleKeys.contains(id)) selectedIds.insert(id);
            }
            for (const jsonv2::JsonEdgeId& id : patchResult.createdEdgeIds) {
                const QString key = edgeIdKey(id);
                if (visibleKeys.contains(key)) selectedIds.insert(key);
            }
            QString currentId = pathList->currentItem()
                ? pathList->currentItem()->data(Qt::UserRole).toString() : QString();
            if (!visibleKeys.contains(currentId)) {
                currentId = visibleIds.isEmpty() ? QString() : edgeIdKey(visibleIds.front());
            }
            rebuildPathList(visibleIds, selectedIds, currentId);
            scope->setText(QStringLiteral("范围：%1（%2 条）。路径 ID、方向和端点均以列表中的记录为准。")
                               .arg(scopeLabel).arg(allIds->size()));

            QStringList changedIds;
            for (const jsonv2::JsonEdgeId& id : patchResult.updatedEdgeIds) {
                const int index = findEdgeIndex(edgeIdKey(id));
                if (index >= 0)
                    changedIds.push_back(edgeMenuText(index));
            }
            QStringList createdIds;
            for (const jsonv2::JsonEdgeId& id : patchResult.createdEdgeIds) {
                const int index = findEdgeIndex(edgeIdKey(id));
                if (index >= 0)
                    createdIds.push_back(edgeMenuText(index));
            }
            logHistoricalEdgeConflicts();
            showEdgePatchResultDialog(this, patchResult.updatedCount,
                                      patchResult.splitCount, allIds->size(),
                                      changedIds, createdIds);
        }
        return applied;
    });
    connect(pathList, &QListWidget::currentItemChanged, &dialog,
            [loadCurrentEdge](QListWidgetItem*, QListWidgetItem*) { loadCurrentEdge(); });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    pathList->setCurrentRow(0, QItemSelectionModel::NoUpdate);
    loadCurrentEdge();

    // 避障虚线实时预览：跟随列表中勾选的路径与对话框中的草稿参数。
    auto collectSelectedIndices = [pathList, findEdgeIndex]() {
        QVector<int> selectedIndices;
        QSet<int> seen;
        for (QListWidgetItem* item : pathList->selectedItems()) {
            const int index = findEdgeIndex(item->data(Qt::UserRole).toString());
            if (index >= 0 && !seen.contains(index)) {
                seen.insert(index);
                selectedIndices.push_back(index);
            }
        }
        return selectedIndices;
    };
    auto updateAvoidancePreview = [this, editor, collectSelectedIndices]() {
        const QVector<int> indices = collectSelectedIndices();
        const jsonv2::JsonEdgePatchOperation operation = editor->avoidanceOperation();
        // 取消勾选或选择“清空”时，回落到多选站点的自动预览，而不是整片消失。
        if (indices.isEmpty() || operation == jsonv2::JsonEdgePatchOperation::Remove) {
            refreshAvoidancePreview();
            return;
        }
        QMap<int, jsonv2::JsonAvoidance> overrides;
        if (operation == jsonv2::JsonEdgePatchOperation::Set) {
            const jsonv2::JsonAvoidance draft = editor->avoidanceDraft();
            for (int index : indices) overrides.insert(index, draft);
        }
        applyAvoidancePreview(indices, overrides);
    };
    editor->setAvoidancePreviewCallback(updateAvoidancePreview);
    editor->setAppliedCallback(updateAvoidancePreview);
    connect(pathList, &QListWidget::itemSelectionChanged, &dialog,
            [updateAvoidancePreview]() { updateAvoidancePreview(); });
    connect(directionFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog,
            [visibleIdsForFilter, currentSideFilter, rebuildPathList, updateAvoidancePreview](
                int) {
                const QVector<jsonv2::JsonEdgeId> visibleIds =
                    visibleIdsForFilter(currentSideFilter());
                QSet<QString> selectedIds;
                for (const jsonv2::JsonEdgeId& id : visibleIds) {
                    selectedIds.insert(edgeIdKey(id));
                }
                const QString currentId =
                    visibleIds.isEmpty() ? QString() : edgeIdKey(visibleIds.front());
                rebuildPathList(visibleIds, selectedIds, currentId);
                updateAvoidancePreview();
            });
    updateAvoidancePreview();

    const QSize dialogSize = dialog.size().expandedTo(
        dialog.sizeHint().expandedTo(dialog.minimumSize()));
    DialogPresenter::execDetachedAt(
        &dialog, this, pathEditDialogPosition(this, dialogSize));
    // 关闭对话框后恢复“多选站点自动显示避障区域”。
    refreshAvoidancePreview();
}

bool JsonEditorWidget::applyEdgeRecordWithTopology(
    int edgeIndex, const QJsonObject& object, const QString& commandText,
    QString* errorMessage, jsonv2::EdgeEditResult* editResult) {
    jsonv2::EdgeEditResult result = service_.replaceEdgeRecord(edgeIndex, object, commandText);
    if (result.status == jsonv2::EdgeEditStatus::MergeRequired) {
        const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
        if (result.primaryIndex < 0 || result.primaryIndex >= edges.size() ||
            result.secondaryIndex < 0 || result.secondaryIndex >= edges.size()) {
            if (errorMessage) *errorMessage = QStringLiteral("无法定位待合并的反向路径。");
            return false;
        }
        const jsonv2::JsonEdge& current = edges.at(result.primaryIndex);
        const jsonv2::JsonEdge& opposite = edges.at(result.secondaryIndex);
        QMessageBox dialog(this);
        dialog.setWindowTitle(QStringLiteral("合并双向路径"));
        dialog.setIcon(QMessageBox::Question);
        dialog.setText(QStringLiteral("检测到反方向单向路径。请选择合并为 BOTH 后保留的属性。"));
        QPushButton* keepCurrent = dialog.addButton(
            QStringLiteral("保留 %1 -> %2 属性").arg(current.from, current.to),
            QMessageBox::AcceptRole);
        QPushButton* keepOpposite = dialog.addButton(
            QStringLiteral("保留 %1 -> %2 属性").arg(opposite.from, opposite.to),
            QMessageBox::ActionRole);
        dialog.addButton(QMessageBox::Cancel);
        DialogPresenter::exec(&dialog, this);
        jsonv2::EdgeMergeAttributeSource source = jsonv2::EdgeMergeAttributeSource::RequireSelection;
        if (dialog.clickedButton() == keepCurrent) {
            source = jsonv2::EdgeMergeAttributeSource::CurrentEdge;
        } else if (dialog.clickedButton() == keepOpposite) {
            source = jsonv2::EdgeMergeAttributeSource::OppositeEdge;
        } else {
            return false;
        }
        result = service_.replaceEdgeRecord(edgeIndex, object, commandText, source);
    }
    if (result.status != jsonv2::EdgeEditStatus::Applied) {
        if (errorMessage) *errorMessage = result.message;
        return false;
    }
    if (editResult) *editResult = result;
    if (result.topologyChanged) {
        resetTopologyEditingState();
    }
    return true;
}

void JsonEditorWidget::resetTopologyEditingState() {
    if (curvePanel_) curvePanel_->hide();
    boxSelecting_ = false;
    if (canvas_) canvas_->cancelBoxSelection();
    curvePanelUpdating_ = false;
    curveFitNodeIds_.clear();
    virtualNodeOrder_.clear();
    selectedNodeIds_.clear();
    activeCurveEdge_ = -1;
    draggingCurveControl_ = -1;
    curveDragChanged_ = false;
    curveEditRow_ = -1;
    curveDragBefore_ = jsonv2::JsonMapDocument();
    curveEditBase_ = jsonv2::JsonMapDocument();
    curveEditTemplate_ = jsonv2::JsonEdge();
    if (canvas_) canvas_->setCurveControlModeActive(false);
    if (canvas_) canvas_->setCurveControlDragActive(false);
    if (markerPublisher_) {
        markerPublisher_->setSelectedNodes(QStringList());
        markerPublisher_->setCurveHiddenNodes(QStringList());
        markerPublisher_->setVirtualPath();
        markerPublisher_->setActiveCurveEdge(-1);
        markerPublisher_->setAvoidancePreview();
        markerPublisher_->publish();
    }
}

bool JsonEditorWidget::showRecordPropertyDialog(
    const QString& fileName, int index, const QString& title,
    const QString& commandText) {
    QJsonObject object;
    const jsonv2::JsonMapDocument& document = service_.document();
    if (fileName == QStringLiteral("nodes.json") && index >= 0 && index < document.nodes.size())
        object = jsonv2::JsonMapCodec::encodeNode(document.nodes.at(index));
    else if (fileName == QStringLiteral("edges.json") && index >= 0 && index < document.edges.size())
        object = jsonv2::JsonMapCodec::encodeEdge(document.edges.at(index));
    else if (fileName == QStringLiteral("bindings.json") && index >= 0 && index < document.bindings.size())
        object = jsonv2::JsonMapCodec::encodeBinding(document.bindings.at(index));
    else return false;

    QDialog dialog(this);
    dialog.setWindowTitle(title);
    dialog.resize(560, 650);
    auto* layout = new QVBoxLayout(&dialog);
    auto* editor = new JsonRecordPropertyEditor(&dialog);
    editor->setApplyButtonText(QStringLiteral("确定"));
    editor->setReadOnly(false);
    editor->load(fileName, index, object);
    // Deleting duplicate paths shifts edge indices, so re-resolve the edge by id.
    const std::optional<jsonv2::JsonEdgeId> edgeId =
        fileName == QStringLiteral("edges.json") ? std::optional<jsonv2::JsonEdgeId>(
            document.edges.at(index).id)
                                                 : std::nullopt;
    editor->setApplyCallback(
        [this, commandText, edgeId](const QString& targetFile, int targetIndex,
                                    const QJsonObject&, const QJsonObject& next) {
            QString error;
            int currentIndex = targetIndex;
            if (edgeId) {
                currentIndex = -1;
                const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
                for (int i = 0; i < edges.size(); ++i) {
                    if (edges.at(i).id == *edgeId) {
                        currentIndex = i;
                        break;
                    }
                }
            }
            const bool applied = targetFile == QStringLiteral("edges.json")
                ? applyEdgeRecordWithTopology(currentIndex, next, commandText, &error)
                : service_.replaceRecord(targetFile, targetIndex, next, commandText, &error);
            if (!applied) {
                reportEdgeApplyFailure(QStringLiteral("属性无效"),
                    error.isEmpty() ? QStringLiteral("无法应用当前属性。") : error);
            } else if (targetFile == QStringLiteral("edges.json")) {
                logHistoricalEdgeConflicts();
            }
            return applied;
        });
    editor->setAppliedCallback([&dialog]() { dialog.accept(); });
    // 编辑 edges.json 时，避障参数变化后立即以虚线显示当前路径的避障区域。
    if (edgeId) {
        std::function<void()> updatePreview = [this, edgeId, editor]() {
            const QVector<jsonv2::JsonEdge>& edges = service_.document().edges;
            if (!editor->avoidancePresent()) {
                refreshAvoidancePreview();
                return;
            }
            for (int i = 0; i < edges.size(); ++i) {
                if (edges.at(i).id != *edgeId) continue;
                QMap<int, jsonv2::JsonAvoidance> overrides;
                overrides.insert(i, editor->avoidanceDraft());
                applyAvoidancePreview(QVector<int>{i}, overrides);
                break;
            }
        };
        editor->setAvoidancePreviewCallback(updatePreview);
        // 打开即显示当前路径的避障区域，避免在多选预览下改的是另一条路径。
        updatePreview();
    }
    layout->addWidget(editor, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    const QSize dialogSize = dialog.size().expandedTo(
        dialog.sizeHint().expandedTo(dialog.minimumSize()));
    const bool accepted = DialogPresenter::execDetachedAt(
        &dialog, this, pathEditDialogPosition(this, dialogSize)) == QDialog::Accepted;
    if (edgeId) {
        // 关闭对话框后恢复“多选站点自动显示避障区域”。
        refreshAvoidancePreview();
    }
    return accepted;
}

void JsonEditorWidget::showNewBindingDialog(
    const QString& nodeId, const QString& type, const QString& title) {
    showBindingDialog(nodeId, type, -1, title);
}

void JsonEditorWidget::editConnectActions(QPushButton* trigger,
                                          const QStringList& nodeIds,
                                          QDialog* parentDialog,
                                          const QString& moduleType) {
    QPointer<QPushButton> guardedTrigger(trigger);
    if (!guardedTrigger || !parentDialog) return;

    const QJsonArray original = QJsonArray::fromVariantList(
        guardedTrigger->property("actions").toList());
    QDialog editor(parentDialog);
    editor.setWindowTitle(QStringLiteral("编辑 CONNECT 模块动作"));
    editor.resize(1080, 460);
    auto* editorLayout = new QVBoxLayout(&editor);
    auto* table = new QTableWidget(&editor);
    table->setColumnCount(9);
    table->setHorizontalHeaderLabels({QStringLiteral("来源节点"), QStringLiteral("目标节点"),
                                      QStringLiteral("动作"), QStringLiteral("电梯门模式"),
                                      QStringLiteral("等待方式"), QStringLiteral("等待秒数"),
                                      QStringLiteral("超时秒数"), QStringLiteral("保持方式"),
                                      QStringLiteral("保持周期秒")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);

    auto addAction = [table, nodeIds](const QJsonObject& source) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto nodeChoice = [table, row, nodeIds](int column, const QString& value) {
            auto* choice = new QComboBox(table);
            choice->addItem(QStringLiteral("未设置"), QString());
            for (const QString& id : nodeIds) choice->addItem(id, id);
            const int index = choice->findData(value);
            choice->setCurrentIndex(index >= 0 ? index : 0);
            table->setCellWidget(row, column, choice);
        };
        nodeChoice(0, source.value(QStringLiteral("fromNodeId")).toString());
        nodeChoice(1, source.value(QStringLiteral("toNodeId")).toString());
        if (auto* from = qobject_cast<QComboBox*>(table->cellWidget(row, 0))) {
            from->setProperty("sourceAction", source.toVariantMap());
        }
        auto choice = [table, row](int column, const QStringList& values,
                                   const QString& value) {
            auto* box = new QComboBox(table);
            box->addItems(values);
            const int index = box->findText(value);
            box->setCurrentIndex(index >= 0 ? index : 0);
            table->setCellWidget(row, column, box);
        };
        choice(2, {QStringLiteral("open"), QStringLiteral("close"), QStringLiteral("call"),
                   QStringLiteral("transfer"), QStringLiteral("release"), QStringLiteral("reset")},
               source.value(QStringLiteral("action")).toString());
        choice(3, {QString(), QStringLiteral("open"), QStringLiteral("close")},
               source.value(QStringLiteral("doorMode")).toString());
        choice(4, {QStringLiteral("none"), QStringLiteral("timer"), QStringLiteral("feedback")},
               source.value(QStringLiteral("waitMode")).toString(QStringLiteral("none")));
        auto spin = [table, row](int column, double value) {
            auto* box = new QDoubleSpinBox(table);
            box->setRange(0.0, 1000000.0);
            box->setDecimals(3);
            box->setValue(std::max(0.0, value));
            table->setCellWidget(row, column, box);
        };
        spin(5, source.value(QStringLiteral("waitSec")).toDouble());
        spin(6, source.value(QStringLiteral("timeoutSec")).toDouble());
        auto* waitMode = qobject_cast<QComboBox*>(table->cellWidget(row, 4));
        auto* waitSeconds = qobject_cast<QDoubleSpinBox*>(table->cellWidget(row, 5));
        auto* timeoutSeconds = qobject_cast<QDoubleSpinBox*>(table->cellWidget(row, 6));
        if (waitMode && waitSeconds && timeoutSeconds) {
            const auto updateWaitInputs = [waitSeconds, timeoutSeconds](const QString& mode,
                                                                       bool resetDefaults) {
                const bool feedback = mode == QStringLiteral("feedback");
                const bool timer = mode == QStringLiteral("timer");
                if (feedback) waitSeconds->setValue(0.0);
                if (timer) timeoutSeconds->setValue(0.0);
                if (resetDefaults && feedback) timeoutSeconds->setValue(36000.0);
                if (resetDefaults && timer) waitSeconds->setValue(5.0);
                waitSeconds->setEnabled(!feedback);
                timeoutSeconds->setEnabled(!timer);
            };
            QObject::connect(waitMode, &QComboBox::currentTextChanged, waitMode,
                             [updateWaitInputs](const QString& mode) {
                updateWaitInputs(mode, true);
            });
            updateWaitInputs(waitMode->currentText(), false);
        }
        choice(7, {QStringLiteral("once"), QStringLiteral("continuous")},
               source.value(QStringLiteral("maintainMode")).toString(QStringLiteral("once")));
        spin(8, source.value(QStringLiteral("maintainPeriodSec")).toDouble());
    };
    for (const QJsonValue& value : original) addAction(value.toObject());
    editorLayout->addWidget(table, 1);

    auto* controls = new QHBoxLayout();
    auto* add = new QPushButton(QStringLiteral("添加动作"), &editor);
    auto* remove = new QPushButton(QStringLiteral("删除选中"), &editor);
    controls->addWidget(add);
    controls->addWidget(remove);
    controls->addStretch();
    editorLayout->addLayout(controls);
    QObject::connect(add, &QPushButton::clicked, &editor,
                     [addAction, moduleType]() {
        QJsonObject action;
        if (moduleType == QStringLiteral("door") || moduleType == QStringLiteral("elevator")) {
            action[QStringLiteral("timeoutSec")] = 36000.0;
        }
        addAction(action);
    });
    QObject::connect(remove, &QPushButton::clicked, &editor, [table]() {
        if (table->currentRow() >= 0) table->removeRow(table->currentRow());
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         &editor);
    editorLayout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &editor,
                     [&editor, table, guardedTrigger, nodeIds]() {
        QJsonArray actions;
        for (int row = 0; row < table->rowCount(); ++row) {
            auto* from = qobject_cast<QComboBox*>(table->cellWidget(row, 0));
            auto* to = qobject_cast<QComboBox*>(table->cellWidget(row, 1));
            auto* kind = qobject_cast<QComboBox*>(table->cellWidget(row, 2));
            auto* door = qobject_cast<QComboBox*>(table->cellWidget(row, 3));
            auto* wait = qobject_cast<QComboBox*>(table->cellWidget(row, 4));
            auto* waitSec = qobject_cast<QDoubleSpinBox*>(table->cellWidget(row, 5));
            auto* timeout = qobject_cast<QDoubleSpinBox*>(table->cellWidget(row, 6));
            auto* maintain = qobject_cast<QComboBox*>(table->cellWidget(row, 7));
            auto* period = qobject_cast<QDoubleSpinBox*>(table->cellWidget(row, 8));
            if (!from || !to || !kind || !door || !wait || !waitSec || !timeout ||
                !maintain || !period) {
                QMessageBox::warning(&editor, QStringLiteral("属性无效"),
                                     QStringLiteral("动作表格控件未正确创建。"));
                return;
            }
            const QString fromId = from->currentData().toString();
            const QString toId = to->currentData().toString();
            if (fromId.isEmpty() && toId.isEmpty()) {
                QMessageBox::warning(&editor, QStringLiteral("属性无效"),
                                     QStringLiteral("每个动作至少需要来源节点或目标节点。"));
                return;
            }
            if ((!fromId.isEmpty() && !nodeIds.contains(fromId)) ||
                (!toId.isEmpty() && !nodeIds.contains(toId))) {
                QMessageBox::warning(&editor, QStringLiteral("属性无效"),
                                     QStringLiteral("动作引用了不存在的节点。"));
                return;
            }
            const QString actionName = kind->currentText().trimmed();
            if (actionName.isEmpty()) {
                QMessageBox::warning(&editor, QStringLiteral("属性无效"),
                                     QStringLiteral("动作类型不能为空。"));
                return;
            }
            const QString maintainMode = maintain->currentText();
            const double maintainPeriod = period->value();
            if (maintainMode == QStringLiteral("continuous") && maintainPeriod <= 0.0) {
                QMessageBox::warning(&editor, QStringLiteral("属性无效"),
                                     QStringLiteral("continuous 模式的保持周期必须大于 0。"));
                return;
            }
            const QString waitMode = wait->currentText();
            QJsonObject action = QJsonObject::fromVariantMap(
                from->property("sourceAction").toMap());
            action.remove(QStringLiteral("fromNodeId"));
            action.remove(QStringLiteral("toNodeId"));
            action.remove(QStringLiteral("action"));
            action.remove(QStringLiteral("doorMode"));
            action.remove(QStringLiteral("waitMode"));
            action.remove(QStringLiteral("waitSec"));
            action.remove(QStringLiteral("timeoutSec"));
            action.remove(QStringLiteral("maintainMode"));
            action.remove(QStringLiteral("maintainPeriodSec"));
            if (!fromId.isEmpty()) action[QStringLiteral("fromNodeId")] = fromId;
            if (!toId.isEmpty()) action[QStringLiteral("toNodeId")] = toId;
            action[QStringLiteral("action")] = actionName;
            if (!door->currentText().isEmpty()) action[QStringLiteral("doorMode")] = door->currentText();
            action[QStringLiteral("waitMode")] = waitMode;
            action[QStringLiteral("waitSec")] = waitSec->value();
            action[QStringLiteral("timeoutSec")] = timeout->value();
            action[QStringLiteral("maintainMode")] = maintainMode;
            action[QStringLiteral("maintainPeriodSec")] =
                maintainMode == QStringLiteral("once") ? 0.0 : maintainPeriod;
            actions.append(action);
        }
        if (!guardedTrigger) return;
        guardedTrigger->setProperty("actions", actions.toVariantList());
        guardedTrigger->setText(actions.isEmpty() ? QStringLiteral("未配置")
                                                   : QStringLiteral("%1 项").arg(actions.size()));
        editor.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
    DialogPresenter::exec(&editor, parentDialog);
}

void JsonEditorWidget::showBindingDialog(
    const QString& nodeId, const QString& type, int bindingIndex,
    const QString& title, const QStringList& targetNodeIds) {
    const jsonv2::JsonNode* node = service_.node(nodeId);
    if (!node) return;
    const QString nodeName = node->name;

    // 批量模式：一次编辑统一写入多个站点（当前仅库位属性使用）
    QStringList targets;
    targets.push_back(nodeId);
    for (const QString& id : targetNodeIds) {
        if (id == nodeId || id.isEmpty() || targets.contains(id)) continue;
        if (service_.node(id)) targets.push_back(id);
    }
    const bool batch = targets.size() > 1;

    const jsonv2::JsonMapDocument baseDocument = workspace_.document();
    QJsonObject object{{QStringLiteral("pointId"), nodeId},
                       {QStringLiteral("pointName"), nodeName},
                       {QStringLiteral("type"), type}};
    if (bindingIndex >= 0 && bindingIndex < service_.document().bindings.size()) {
        object = jsonv2::JsonMapCodec::encodeBinding(
            service_.document().bindings.at(bindingIndex));
    } else if (type == QStringLiteral("STOCK")) {
        object[QStringLiteral("geometry")] = QJsonObject{
            {QStringLiteral("shape"), QStringLiteral("box")},
            {QStringLiteral("size"), QJsonObject{{QStringLiteral("x"), 1.0},
                                                   {QStringLiteral("y"), 1.0},
                                                   {QStringLiteral("z"), 1.0}}},
            {QStringLiteral("pose"), QJsonObject{
                {QStringLiteral("position"), QJsonObject{{QStringLiteral("x"), 0.0},
                                                            {QStringLiteral("y"), 0.0},
                                                            {QStringLiteral("z"), 0.0}}},
                {QStringLiteral("yaw"), 0.0}}}};
        // 单站点新建：默认读取站点名填入库位名称/编号，避免逐个手输
        if (!batch && !nodeName.isEmpty()) {
            object[QStringLiteral("stockProperties")] = QJsonObject{
                {QStringLiteral("shelfName"), nodeName},
                {QStringLiteral("shelfCode"), nodeName}};
        }
    }

    QDialog dialog(this);
    dialog.setWindowTitle(title);
    dialog.setWindowFlags(Qt::Dialog | Qt::WindowTitleHint |
                          Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint);
    dialog.setMinimumWidth(500);
    dialog.resize(600, 680);
    auto* outerLayout = new QVBoxLayout(&dialog);
    auto* scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto* content = new QWidget(scroll);
    auto* layout = new QVBoxLayout(content);
    scroll->setWidget(content);
    outerLayout->addWidget(scroll, 1);
    auto* summary = new QLabel(&dialog);
    if (batch) {
        summary->setText(QStringLiteral("站点: %1").arg(targets.join(QStringLiteral("、"))));
    } else {
        summary->setText(QStringLiteral("站点: %1%2").arg(nodeId,
            nodeName.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(nodeName)));
    }
    summary->setStyleSheet(QStringLiteral("font-weight: 600;"));
    layout->addWidget(summary);
    auto* form = new QFormLayout();
    layout->addLayout(form);

    auto csvText = [](const QJsonArray& array) {
        QStringList values;
        for (const QJsonValue& value : array) values.push_back(value.toString());
        return values.join(QStringLiteral(", "));
    };
    auto csvArray = [](const QString& text) {
        QJsonArray array;
        for (const QString& value : text.split(QLatin1Char(','), QString::SkipEmptyParts))
            array.append(value.trimmed());
        return array;
    };
    QStringList adjacentNodeIds;
    QSet<QString> predecessorNodeSet;
    QSet<QString> successorNodeSet;
    for (const jsonv2::JsonEdge& edge : service_.document().edges) {
        if (edge.from == nodeId && edge.to != nodeId) adjacentNodeIds.push_back(edge.to);
        if (edge.to == nodeId && edge.from != nodeId) adjacentNodeIds.push_back(edge.from);
        if (edge.direction == QStringLiteral("ONE")) {
            if (edge.to == nodeId && edge.from != nodeId)
                predecessorNodeSet.insert(edge.from);
            if (edge.from == nodeId && edge.to != nodeId)
                successorNodeSet.insert(edge.to);
        } else if (edge.direction == QStringLiteral("BOTH")) {
            if (edge.to == nodeId && edge.from != nodeId) {
                predecessorNodeSet.insert(edge.from);
                successorNodeSet.insert(edge.from);
            }
            if (edge.from == nodeId && edge.to != nodeId) {
                predecessorNodeSet.insert(edge.to);
                successorNodeSet.insert(edge.to);
            }
        }
    }
    adjacentNodeIds.removeDuplicates();
    QStringList predecessorNodeIds = predecessorNodeSet.values();
    QStringList successorNodeIds = successorNodeSet.values();
    std::sort(predecessorNodeIds.begin(), predecessorNodeIds.end());
    std::sort(successorNodeIds.begin(), successorNodeIds.end());
    QStringList connectActionNodeIds;
    for (const jsonv2::JsonNode& candidate : service_.document().nodes)
        connectActionNodeIds.push_back(candidate.id);
    struct GeometryFields {
        QCheckBox* enabled = nullptr;
        QDoubleSpinBox* sizeX = nullptr;
        QDoubleSpinBox* sizeY = nullptr;
        QDoubleSpinBox* sizeZ = nullptr;
        QDoubleSpinBox* positionX = nullptr;
        QDoubleSpinBox* positionY = nullptr;
        QDoubleSpinBox* positionZ = nullptr;
        QDoubleSpinBox* yaw = nullptr;
        bool required = false;
    };
    auto makeGeometryFields = [&](QVBoxLayout* targetLayout, const QString& title,
                                  const QJsonObject& source, bool required) {
        GeometryFields fields;
        fields.required = required;
        auto* group = new QGroupBox(title, &dialog);
        auto* grid = new QGridLayout(group);
        if (!required) {
            fields.enabled = new QCheckBox(QStringLiteral("启用 geometry"), group);
            fields.enabled->setChecked(!source.isEmpty());
            grid->addWidget(fields.enabled, 0, 0, 1, 4);
        }
        const QJsonObject size = source.value(QStringLiteral("size")).toObject();
        const QJsonObject pose = source.value(QStringLiteral("pose")).toObject();
        const QJsonObject position = pose.value(QStringLiteral("position")).toObject();
        auto number = [group](double value, double minimum, double maximum) {
            auto* spin = new QDoubleSpinBox(group);
            spin->setRange(minimum, maximum);
            spin->setDecimals(4);
            spin->setValue(value);
            return spin;
        };
        fields.sizeX = number(size.value(QStringLiteral("x")).toDouble(), 0.0, 1000000.0);
        fields.sizeY = number(size.value(QStringLiteral("y")).toDouble(), 0.0, 1000000.0);
        fields.sizeZ = number(size.value(QStringLiteral("z")).toDouble(), 0.0, 1000000.0);
        fields.positionX = number(position.value(QStringLiteral("x")).toDouble(), -1000000.0, 1000000.0);
        fields.positionY = number(position.value(QStringLiteral("y")).toDouble(), -1000000.0, 1000000.0);
        fields.positionZ = number(position.value(QStringLiteral("z")).toDouble(), -1000000.0, 1000000.0);
        fields.yaw = number(pose.value(QStringLiteral("yaw")).toDouble(), -1000000.0, 1000000.0);
        const int row = required ? 0 : 1;
        grid->addWidget(new QLabel(QStringLiteral("长度 X / 宽度 Y / 高度 Z (m)"), group), row, 0);
        grid->addWidget(fields.sizeX, row, 1);
        grid->addWidget(fields.sizeY, row, 2);
        grid->addWidget(fields.sizeZ, row, 3);
        grid->addWidget(new QLabel(QStringLiteral("局部偏移 X / Y / Z (m)"), group), row + 1, 0);
        grid->addWidget(fields.positionX, row + 1, 1);
        grid->addWidget(fields.positionY, row + 1, 2);
        grid->addWidget(fields.positionZ, row + 1, 3);
        grid->addWidget(new QLabel(QStringLiteral("附加 yaw (rad)"), group), row + 2, 0);
        grid->addWidget(fields.yaw, row + 2, 1);
        targetLayout->addWidget(group);
        return fields;
    };

    QLineEdit* chargerIp = nullptr;
    QLineEdit* vehicleIps = nullptr;
    QLineEdit* vehicleNames = nullptr;
    QLineEdit* boundCarports = nullptr;
    QCheckBox* enabled = nullptr;
    QSpinBox* actionType = nullptr;
    QSpinBox* actionMode = nullptr;
    QSpinBox* walkRequest = nullptr;
    QTableWidget* actionRulesTable = nullptr;
    QVector<QUuid> initialActionIds;
    QString initialRuleKey;
    int linkedReferenceCount = 0;
    int ambiguousReferenceCount = 0;
    bool legacyRemapApplies = false;
    GeometryFields geometryFields;
    QTableWidget* modules = nullptr;
    QLineEdit* shelfName = nullptr;
    QLineEdit* shelfCode = nullptr;
    bool stockNameManuallyEdited = false;
    bool stockCodeManuallyEdited = false;
    QDoubleSpinBox* storageHeight = nullptr;
    QDoubleSpinBox* maxLoad = nullptr;
    QDoubleSpinBox* liftSpeed = nullptr;
    QDoubleSpinBox* lowerSpeed = nullptr;
    QDoubleSpinBox* liftHeight = nullptr;
    QDoubleSpinBox* lateralDistance = nullptr;
    QDoubleSpinBox* longitudinalDistance = nullptr;
    QDoubleSpinBox* diagonalDistance = nullptr;
    QCheckBox* approachProfileEnabled = nullptr;
    QCheckBox* approachPreviewEnabled = nullptr;
    QTableWidget* linkedActions = nullptr;

    if (type == QStringLiteral("CHARGE")) {
        chargerIp = new QLineEdit(object.value(QStringLiteral("chargerIp")).toString(), &dialog);
        vehicleIps = new QLineEdit(csvText(object.value(QStringLiteral("boundVehicleIps")).toArray()), &dialog);
        vehicleNames = new QLineEdit(csvText(object.value(QStringLiteral("boundVehicleNames")).toArray()), &dialog);
        form->addRow(QStringLiteral("充电桩 IP"), chargerIp);
        form->addRow(QStringLiteral("车辆 IP（逗号分隔）"), vehicleIps);
        form->addRow(QStringLiteral("车辆名称（逗号分隔）"), vehicleNames);
        geometryFields = makeGeometryFields(layout, QStringLiteral("实体几何"),
                                             object.value(QStringLiteral("geometry")).toObject(), false);
    } else if (type == QStringLiteral("STOP")) {
        vehicleIps = new QLineEdit(csvText(object.value(QStringLiteral("boundVehicleIps")).toArray()), &dialog);
        vehicleNames = new QLineEdit(csvText(object.value(QStringLiteral("boundVehicleNames")).toArray()), &dialog);
        form->addRow(QStringLiteral("车辆 IP（逗号分隔）"), vehicleIps);
        form->addRow(QStringLiteral("车辆名称（逗号分隔）"), vehicleNames);
    } else if (type == QStringLiteral("ACTION") || type == QStringLiteral("PRE_POINT")) {
        if (type == QStringLiteral("PRE_POINT")) {
            boundCarports = new QLineEdit(
                csvText(object.value(QStringLiteral("boundCarports")).toArray()), &dialog);
            form->addRow(QStringLiteral("绑定库位（逗号分隔）"), boundCarports);
        }
        layout->addWidget(new QLabel(QStringLiteral("路线方向规则"), &dialog));
        actionRulesTable = new QTableWidget(&dialog);
        actionRulesTable->setColumnCount(3);
        actionRulesTable->setHorizontalHeaderLabels({QStringLiteral("来源节点"),
                                                     QStringLiteral("目标节点"),
                                                     QStringLiteral("动作列表")});
        actionRulesTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        actionRulesTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        actionRulesTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        actionRulesTable->verticalHeader()->setDefaultSectionSize(100);
        auto refreshDirectionChoices = [actionRulesTable, &predecessorNodeIds,
                                        &successorNodeIds]() {
            // 来源节点与目标节点均不做跨规则去重/唯一限制：
            // 每条规则的下拉始终展示全部前驱/后继候选，可任意重复选择。
            for (int row = 0; row < actionRulesTable->rowCount(); ++row) {
                for (int column = 0; column < 2; ++column) {
                    auto* choice =
                        qobject_cast<QComboBox*>(actionRulesTable->cellWidget(row, column));
                    if (!choice) continue;
                    const QString current = choice->currentData().toString();
                    const QStringList& candidates = column == 0
                        ? predecessorNodeIds : successorNodeIds;
                    const QSignalBlocker blocker(choice);
                    choice->clear();
                    choice->addItem(QStringLiteral("不限方向"), QString());
                    for (const QString& id : candidates)
                        choice->addItem(id, id);
                    if (!current.isEmpty() && choice->findData(current) < 0)
                        choice->addItem(QStringLiteral("%1（当前配置）").arg(current), current);
                    choice->setCurrentIndex(std::max(0, choice->findData(current)));
                }
            }
        };
        auto addRuleRow = [actionRulesTable, &dialog, &predecessorNodeIds,
                           &successorNodeIds, refreshDirectionChoices](const QJsonObject& source) {
            const int row = actionRulesTable->rowCount();
            actionRulesTable->insertRow(row);
            auto makeDirectionChoice = [actionRulesTable](const QStringList& candidates,
                                                          const QString& value,
                                                          const QString& fieldLabel) {
                auto* choice = new QComboBox(actionRulesTable);
                choice->addItem(QStringLiteral("不限方向"), QString());
                for (const QString& id : candidates) choice->addItem(id, id);
                if (!value.isEmpty() && choice->findData(value) < 0)
                    choice->addItem(QStringLiteral("%1（当前配置）").arg(value), value);
                const int index = choice->findData(value);
                choice->setCurrentIndex(index >= 0 ? index : 0);
                choice->setToolTip(fieldLabel);
                return choice;
            };
            const QString sourceId = source.value(QStringLiteral("fromNodeId")).toString();
            const QString targetId = source.value(QStringLiteral("toNodeId")).toString();
            auto* sourceChoice = makeDirectionChoice(
                predecessorNodeIds, sourceId, QStringLiteral("当前点的直接前驱节点"));
            auto* targetChoice = makeDirectionChoice(
                successorNodeIds, targetId, QStringLiteral("当前点的直接后继节点"));
            sourceChoice->setProperty("sourceRule", source.toVariantMap());
            actionRulesTable->setCellWidget(row, 0, sourceChoice);
            actionRulesTable->setCellWidget(row, 1, targetChoice);
            connect(sourceChoice, QOverload<int>::of(&QComboBox::currentIndexChanged),
                    &dialog, [refreshDirectionChoices](int) { refreshDirectionChoices(); });
            connect(targetChoice, QOverload<int>::of(&QComboBox::currentIndexChanged),
                    &dialog, [refreshDirectionChoices](int) { refreshDirectionChoices(); });

            auto* editor = new JsonActionListEditor(actionRulesTable);
            editor->setActions(source.value(QStringLiteral("actions")).toArray());
            actionRulesTable->setCellWidget(row, 2, editor);
            actionRulesTable->setRowHeight(row, 150);
            actionRulesTable->selectRow(row);
            refreshDirectionChoices();
        };
        QJsonArray rules = object.value(QStringLiteral("actionRules")).toArray();
        if (rules.isEmpty()) rules.append(QJsonObject{{QStringLiteral("actions"), QJsonArray{}}});
        for (const QJsonValue& value : rules) addRuleRow(value.toObject());
        layout->addWidget(actionRulesTable);
        auto* ruleButtons = new QHBoxLayout();
        auto* addRule = new QPushButton(QStringLiteral("新增规则"), &dialog);
        auto* removeRule = new QPushButton(QStringLiteral("删除规则"), &dialog);
        auto* moveUp = new QPushButton(QStringLiteral("上移"), &dialog);
        auto* moveDown = new QPushButton(QStringLiteral("下移"), &dialog);
        moveUp->setVisible(kShowStationReorderButtons);
        moveDown->setVisible(kShowStationReorderButtons);
        ruleButtons->addWidget(addRule);
        ruleButtons->addWidget(removeRule);
        ruleButtons->addWidget(moveUp);
        ruleButtons->addWidget(moveDown);
        ruleButtons->addStretch();
        auto updateRuleButtons = [actionRulesTable, removeRule, moveUp, moveDown]() {
            const int row = actionRulesTable->currentRow();
            const int count = actionRulesTable->rowCount();
            if (removeRule) removeRule->setEnabled(row >= 0 && count > 1);
            moveUp->setEnabled(row > 0);
            moveDown->setEnabled(row >= 0 && row + 1 < count);
        };
        connect(addRule, &QPushButton::clicked, &dialog, [addRuleRow]() {
            addRuleRow(QJsonObject{{QStringLiteral("actions"), QJsonArray{}}});
        });
        connect(removeRule, &QPushButton::clicked, &dialog,
                [actionRulesTable, updateRuleButtons, refreshDirectionChoices]() {
            if (actionRulesTable->currentRow() >= 0 && actionRulesTable->rowCount() > 1)
                actionRulesTable->removeRow(actionRulesTable->currentRow());
            refreshDirectionChoices();
            updateRuleButtons();
        });
        auto moveRule = [actionRulesTable, refreshDirectionChoices](int delta) {
            const int row = actionRulesTable->currentRow();
            const int target = row + delta;
            if (row < 0 || target < 0 || target >= actionRulesTable->rowCount()) return;
            auto* source = qobject_cast<QComboBox*>(actionRulesTable->cellWidget(row, 0));
            auto* targetChoice = qobject_cast<QComboBox*>(actionRulesTable->cellWidget(row, 1));
            auto* actions = qobject_cast<JsonActionListEditor*>(actionRulesTable->cellWidget(row, 2));
            auto* targetSource = qobject_cast<QComboBox*>(actionRulesTable->cellWidget(target, 0));
            auto* targetTargetChoice =
                qobject_cast<QComboBox*>(actionRulesTable->cellWidget(target, 1));
            auto* targetActions =
                qobject_cast<JsonActionListEditor*>(actionRulesTable->cellWidget(target, 2));
            if (!source || !targetChoice || !actions || !targetSource ||
                !targetTargetChoice || !targetActions) return;
            const QString rowSource = source->currentData().toString();
            const QString targetRowSource = targetSource->currentData().toString();
            const QString rowTarget = targetChoice->currentData().toString();
            const QString targetRowTarget = targetTargetChoice->currentData().toString();
            const QVariant rowRule = source->property("sourceRule");
            const QVariant targetRowRule = targetSource->property("sourceRule");
            const QJsonArray rowActions = actions->actionsSnapshot();
            const QJsonArray targetRowActions = targetActions->actionsSnapshot();
            source->setCurrentIndex(std::max(0, source->findData(targetRowSource)));
            if (source->currentData().toString() != targetRowSource &&
                !targetRowSource.isEmpty()) {
                source->addItem(targetRowSource, targetRowSource);
                source->setCurrentIndex(source->count() - 1);
            }
            source->setProperty("sourceRule", targetRowRule);
            targetSource->setCurrentIndex(std::max(0, targetSource->findData(rowSource)));
            if (targetSource->currentData().toString() != rowSource && !rowSource.isEmpty()) {
                targetSource->addItem(rowSource, rowSource);
                targetSource->setCurrentIndex(targetSource->count() - 1);
            }
            targetSource->setProperty("sourceRule", rowRule);
            targetChoice->setCurrentIndex(std::max(0, targetChoice->findData(targetRowTarget)));
            if (targetChoice->currentData().toString() != targetRowTarget &&
                !targetRowTarget.isEmpty()) {
                targetChoice->addItem(targetRowTarget, targetRowTarget);
                targetChoice->setCurrentIndex(targetChoice->count() - 1);
            }
            targetTargetChoice->setCurrentIndex(
                std::max(0, targetTargetChoice->findData(rowTarget)));
            if (targetTargetChoice->currentData().toString() != rowTarget && !rowTarget.isEmpty()) {
                targetTargetChoice->addItem(rowTarget, rowTarget);
                targetTargetChoice->setCurrentIndex(targetTargetChoice->count() - 1);
            }
            actions->setActions(targetRowActions);
            targetActions->setActions(rowActions);
            refreshDirectionChoices();
            actionRulesTable->selectRow(target);
        };
        connect(actionRulesTable, &QTableWidget::currentCellChanged, &dialog,
                [updateRuleButtons](int, int, int, int) { updateRuleButtons(); });
        connect(moveUp, &QPushButton::clicked, &dialog, [moveRule]() { moveRule(-1); });
        connect(moveDown, &QPushButton::clicked, &dialog, [moveRule]() { moveRule(1); });
        updateRuleButtons();
        layout->addLayout(ruleButtons);

        if (actionRulesTable->rowCount() == 1) {
            if (auto* editor = qobject_cast<JsonActionListEditor*>(
                    actionRulesTable->cellWidget(0, 2))) {
                initialActionIds = editor->actionIds();
            }
            if (auto* sourceChoice = qobject_cast<QComboBox*>(
                    actionRulesTable->cellWidget(0, 0))) {
                auto* targetChoice = qobject_cast<QComboBox*>(
                    actionRulesTable->cellWidget(0, 1));
                initialRuleKey = sourceChoice->currentData().toString() + QLatin1Char('\n') +
                    (targetChoice ? targetChoice->currentData().toString() : QString());
            }
        }
        int actionBindingCount = 0;
        int prePointBindingCount = 0;
        for (const jsonv2::JsonBinding& binding : service_.document().bindings) {
            if (binding.pointId != nodeId) continue;
            if (binding.type == QStringLiteral("ACTION")) ++actionBindingCount;
            else if (binding.type == QStringLiteral("PRE_POINT")) ++prePointBindingCount;
        }
        // 只有该点不存在“另一种”动作类绑定时，未标注类型的旧引用才沿用旧的自动同步；
        // 同一类型存在多条绑定时不构成歧义（类型仍唯一），因此不看绑定条数。
        const bool hasOtherActionLikeType =
            type == QStringLiteral("ACTION") ? prePointBindingCount > 0
                                             : actionBindingCount > 0;
        legacyRemapApplies = !hasOtherActionLikeType;
        for (const jsonv2::JsonBinding& binding : service_.document().bindings) {
            const auto* stock = std::get_if<jsonv2::JsonStockBinding>(&binding.payload);
            if (!stock) continue;
            bool relevant = false;
            bool untyped = false;
            for (const jsonv2::JsonLinkedAction& link : stock->linkedActions) {
                if (link.pointId != nodeId) continue;
                if (link.bindingType == type ||
                    (link.bindingType.isEmpty() && legacyRemapApplies)) {
                    relevant = true;
                    break;
                }
                if (link.bindingType.isEmpty()) untyped = true;
            }
            if (relevant) ++linkedReferenceCount;
            else if (untyped) ++ambiguousReferenceCount;
        }
        if (linkedReferenceCount > 0) {
            auto* referenceHint = new QLabel(
                QStringLiteral("该动作点被 %1 个库位引用动作序号；保存时会同步调整引用（删除动作会移除对应引用）。")
                    .arg(linkedReferenceCount),
                &dialog);
            referenceHint->setWordWrap(true);
            layout->addWidget(referenceHint);
        }
        if (ambiguousReferenceCount > 0) {
            auto* ambiguousHint = new QLabel(
                QStringLiteral("另有 %1 个库位的引用未标注属性类型，且该点同时存在动作属性与前置点属性；"
                               "保存时不会自动调整这些引用，请手动核对。")
                    .arg(ambiguousReferenceCount),
                &dialog);
            ambiguousHint->setWordWrap(true);
            layout->addWidget(ambiguousHint);
        }
    } else if (type == QStringLiteral("DETECT") || type == QStringLiteral("CONNECT")) {
        const bool isConnect = type == QStringLiteral("CONNECT");
        if (!isConnect) {
            enabled = new QCheckBox(QStringLiteral("启用"), &dialog);
            enabled->setChecked(object.value(QStringLiteral("enabled")).toBool(true));
            actionType = new QSpinBox(&dialog);
            actionMode = new QSpinBox(&dialog);
            actionType->setRange(-1000000, 1000000);
            actionMode->setRange(-1000000, 1000000);
            actionType->setValue(object.value(QStringLiteral("actionType")).toInt());
            actionMode->setValue(object.value(QStringLiteral("actionMode")).toInt());
            form->addRow(QStringLiteral("状态"), enabled);
            form->addRow(QStringLiteral("动作类型"), actionType);
            form->addRow(QStringLiteral("动作模式"), actionMode);
        }
        layout->addWidget(new QLabel(isConnect ? QStringLiteral("CONNECT 模块")
                                               : QStringLiteral("检测模块"), &dialog));
        modules = new QTableWidget(&dialog);
        modules->setColumnCount(isConnect ? 5 : 2);
        modules->setHorizontalHeaderLabels(isConnect
            ? QStringList{QStringLiteral("模块编码"), QStringLiteral("模块类型"),
                          QStringLiteral("模块 geometry"), QStringLiteral("电梯角色"),
                          QStringLiteral("模块动作")}
            : QStringList{QStringLiteral("模块编码"), QStringLiteral("模块类型")});
        modules->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int column = 1; column < modules->columnCount(); ++column)
            modules->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);

        auto addModule = [this, modules, &dialog, &makeGeometryFields, isConnect, connectActionNodeIds]
                         (const QString& code, const QString& moduleType,
                          const QJsonObject& source = QJsonObject()) {
            const int row = modules->rowCount();
            modules->insertRow(row);
            modules->setItem(row, 0, new QTableWidgetItem(code));
            auto* choice = new QComboBox(modules);
            choice->addItems({QStringLiteral("sensor"), QStringLiteral("camera"),
                              QStringLiteral("conveyor"), QStringLiteral("door"), QStringLiteral("elevator"),
                              QStringLiteral("lift"), QStringLiteral("custom")});
            choice->setCurrentText(moduleType.isEmpty() ? QStringLiteral("custom") : moduleType);
            choice->setProperty("sourceModule", source.toVariantMap());
            modules->setCellWidget(row, 1, choice);
            if (!isConnect) return;
            auto* geometry = new QPushButton(source.contains(QStringLiteral("geometry"))
                ? QStringLiteral("已配置") : QStringLiteral("未启用"), modules);
            geometry->setProperty("geometry", source.value(QStringLiteral("geometry")).toObject().toVariantMap());
            modules->setCellWidget(row, 2, geometry);
            auto* role = new QComboBox(modules);
            role->addItem(QStringLiteral("无"), QString());
            role->addItem(QStringLiteral("电梯厅"), QStringLiteral("elevator_hall"));
            role->addItem(QStringLiteral("电梯轿厢"), QStringLiteral("elevator_cabin"));
            role->setCurrentIndex(std::max(0, role->findData(source.value(QStringLiteral("connectRole")).toString())));
            role->setEnabled(choice->currentText() == QStringLiteral("elevator"));
            modules->setCellWidget(row, 3, role);
            auto* actions = new QPushButton(&dialog);
            QPointer<QPushButton> guardedActions(actions);
            QPointer<QDialog> guardedDialog(&dialog);
            const int actionCount = source.value(QStringLiteral("actions")).toArray().size();
            actions->setText(actionCount == 0 ? QStringLiteral("未配置") : QStringLiteral("%1 项").arg(actionCount));
            actions->setProperty("actions", source.value(QStringLiteral("actions")).toArray().toVariantList());
            modules->setCellWidget(row, 4, actions);
            QObject::connect(choice, &QComboBox::currentTextChanged, &dialog, [choice, role](const QString&) {
                const bool elevator = choice->currentText() == QStringLiteral("elevator");
                role->setEnabled(elevator);
                if (!elevator) role->setCurrentIndex(0);
            });
            QObject::connect(geometry, &QPushButton::clicked, &dialog, [geometry, &dialog, &makeGeometryFields]() {
                const QJsonObject sourceGeometry = QJsonObject::fromVariantMap(geometry->property("geometry").toMap());
                QDialog editor(&dialog);
                editor.setWindowTitle(QStringLiteral("编辑模块 geometry"));
                auto* editorLayout = new QVBoxLayout(&editor);
                const GeometryFields fields = makeGeometryFields(editorLayout, QStringLiteral("模块实体几何"), sourceGeometry, false);
                auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &editor);
                editorLayout->addWidget(buttons);
                QObject::connect(buttons, &QDialogButtonBox::accepted, &editor, [&]() {
                    if (!fields.enabled->isChecked()) {
                        geometry->setProperty("geometry", QVariantMap()); geometry->setText(QStringLiteral("未启用"));
                    } else if (fields.sizeX->value() <= 0.0 || fields.sizeY->value() <= 0.0 || fields.sizeZ->value() <= 0.0) {
                        QMessageBox::warning(&editor, QStringLiteral("属性无效"), QStringLiteral("模块 geometry 尺寸必须大于零。"));
                        return;
                    } else {
                        QJsonObject value{{QStringLiteral("shape"), QStringLiteral("box")},
                            {QStringLiteral("size"), QJsonObject{{QStringLiteral("x"), fields.sizeX->value()}, {QStringLiteral("y"), fields.sizeY->value()}, {QStringLiteral("z"), fields.sizeZ->value()}}},
                            {QStringLiteral("pose"), QJsonObject{{QStringLiteral("position"), QJsonObject{{QStringLiteral("x"), fields.positionX->value()}, {QStringLiteral("y"), fields.positionY->value()}, {QStringLiteral("z"), fields.positionZ->value()}}}, {QStringLiteral("yaw"), fields.yaw->value()}}}};
                        geometry->setProperty("geometry", value.toVariantMap()); geometry->setText(QStringLiteral("已配置"));
                    }
                    editor.accept();
                });
                QObject::connect(buttons, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
                DialogPresenter::exec(&editor, &dialog);
            });
            QObject::connect(actions, &QPushButton::clicked, &dialog,
                             [this, guardedActions, connectActionNodeIds, guardedDialog, choice]() {
                if (!guardedActions || !guardedDialog) return;
                editConnectActions(guardedActions.data(), connectActionNodeIds,
                                   guardedDialog.data(), choice->currentText());
            });
        };
        for (const QJsonValue& value : object.value(QStringLiteral("modules")).toArray()) {
            const QJsonObject module = value.toObject();
            addModule(module.value(QStringLiteral("code")).toString(), module.value(QStringLiteral("type")).toString(), module);
        }
        if (isConnect && modules->rowCount() == 0) addModule(QStringLiteral("module_1"), QStringLiteral("custom"));
        layout->addWidget(modules);
        auto* moduleButtons = new QHBoxLayout();
        auto* add = new QPushButton(QStringLiteral("添加模块"), &dialog);
        auto* remove = new QPushButton(QStringLiteral("删除选中"), &dialog);
        moduleButtons->addWidget(add); moduleButtons->addWidget(remove); moduleButtons->addStretch();
        connect(add, &QPushButton::clicked, &dialog, [addModule, isConnect]() {
            addModule(isConnect ? QStringLiteral("module") : QString(), isConnect ? QStringLiteral("custom") : QStringLiteral("sensor"));
        });
        connect(remove, &QPushButton::clicked, &dialog, [modules]() {
            if (modules->currentRow() >= 0) modules->removeRow(modules->currentRow());
        });
        layout->addLayout(moduleButtons);
    } else if (type == QStringLiteral("WAIT")) {
        walkRequest = new QSpinBox(&dialog);
        walkRequest->setRange(-1000000, 1000000);
        walkRequest->setValue(object.value(QStringLiteral("walkRequest")).toInt());
        form->addRow(QStringLiteral("行走请求"), walkRequest);
    } else if (type == QStringLiteral("STOCK")) {
        const QJsonObject stock = object.value(QStringLiteral("stockProperties")).toObject();
        const QJsonObject group = stock.value(QStringLiteral("actionGroup")).toObject();
        // 批量模式下名称/编号默认留空，由各站点自身站点名填充；手工输入则统一应用
        shelfName = new QLineEdit(batch ? QString()
                                        : stock.value(QStringLiteral("shelfName")).toString(), &dialog);
        shelfCode = new QLineEdit(batch ? QString()
                                        : stock.value(QStringLiteral("shelfCode")).toString(), &dialog);
        if (batch) {
            shelfName->setClearButtonEnabled(true);
            shelfCode->setClearButtonEnabled(true);
            shelfName->setPlaceholderText(QStringLiteral("默认使用各站点自身站点名"));
            shelfCode->setPlaceholderText(QStringLiteral("默认使用各站点自身站点名"));
        }
        if (batch || bindingIndex < 0) {
            // 新建或批量：编号未手工修改时跟随名称
            QObject::connect(shelfName, &QLineEdit::textEdited, &dialog, [&]() {
                stockNameManuallyEdited = true;
            });
            QObject::connect(shelfCode, &QLineEdit::textEdited, &dialog, [&]() {
                stockCodeManuallyEdited = true;
            });
            QObject::connect(shelfName, &QLineEdit::textChanged, &dialog, [&]() {
                if (stockCodeManuallyEdited) return;
                shelfCode->setText(shelfName->text());
            });
        }
        auto number = [&dialog](double value) {
            auto* edit = new QDoubleSpinBox(&dialog);
            edit->setRange(0.0, 1000000.0);
            edit->setDecimals(4);
            edit->setValue(value);
            return edit;
        };
        maxLoad = number(stock.value(QStringLiteral("maxLoad")).toDouble());
        storageHeight = number(stock.value(QStringLiteral("storageHeight")).toDouble());
        liftSpeed = number(group.value(QStringLiteral("liftSpeed")).toDouble());
        lowerSpeed = number(group.value(QStringLiteral("lowerSpeed")).toDouble());
        liftHeight = number(group.value(QStringLiteral("liftHeight")).toDouble());
        form->addRow(QStringLiteral("库位名称"), shelfName);
        form->addRow(QStringLiteral("库位编号"), shelfCode);
        form->addRow(QStringLiteral("最大负载 (kg)"), maxLoad);
        form->addRow(QStringLiteral("存取基准高度 (m)"), storageHeight);
        form->addRow(QStringLiteral("举升速度"), liftSpeed);
        form->addRow(QStringLiteral("下降速度"), lowerSpeed);
        form->addRow(QStringLiteral("举升高度"), liftHeight);
        geometryFields = makeGeometryFields(layout, QStringLiteral("实体几何（必填）"),
                                             object.value(QStringLiteral("geometry")).toObject(), true);
        const QJsonObject profile = stock.value(QStringLiteral("approachProfile")).toObject();
        approachProfileEnabled = new QCheckBox(QStringLiteral("启用 approachProfile"), &dialog);
        approachProfileEnabled->setChecked(!profile.isEmpty());
        form->addRow(QStringLiteral("靠边路线参数"), approachProfileEnabled);
        auto approachNumber = [&dialog](double value, double minimum) {
            auto* edit = new QDoubleSpinBox(&dialog);
            edit->setRange(minimum, 1000000.0);
            edit->setDecimals(4);
            edit->setValue(value);
            return edit;
        };
        lateralDistance = approachNumber(profile.value(QStringLiteral("lateralDistance")).toDouble(), 0.0001);
        longitudinalDistance = approachNumber(profile.value(QStringLiteral("longitudinalDistance")).toDouble(), 0.0);
        diagonalDistance = approachNumber(profile.value(QStringLiteral("diagonalLongitudinalDistance")).toDouble(), 0.0001);
        form->addRow(QStringLiteral("靠边横向距离 (m)"), lateralDistance);
        form->addRow(QStringLiteral("靠边纵向距离 (m)"), longitudinalDistance);
        form->addRow(QStringLiteral("斜行纵向投影 (m)"), diagonalDistance);
        approachPreviewEnabled = new QCheckBox(QStringLiteral("在地图预览靠边路线"), &dialog);
        form->addRow(QStringLiteral("靠边路线预览"), approachPreviewEnabled);
        layout->addWidget(new QLabel(QStringLiteral("关联动作点"), &dialog));
        linkedActions = new QTableWidget(&dialog);
        linkedActions->setColumnCount(3);
        linkedActions->setHorizontalHeaderLabels({QStringLiteral("动作点 ID"),
                                                  QStringLiteral("动作序号"),
                                                  QStringLiteral("属性类型")});
        linkedActions->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        linkedActions->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        linkedActions->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        auto addLink = [linkedActions](const QString& pointId, int actionIndex,
                                       const QString& bindingType) {
            const int row = linkedActions->rowCount();
            linkedActions->insertRow(row);
            linkedActions->setItem(row, 0, new QTableWidgetItem(pointId));
            auto* index = new QSpinBox(linkedActions);
            index->setRange(0, 1000000);
            index->setValue(actionIndex);
            linkedActions->setCellWidget(row, 1, index);
            auto* kind = new QComboBox(linkedActions);
            kind->addItem(QStringLiteral("自动"), QString());
            kind->addItem(QStringLiteral("动作属性"), QStringLiteral("ACTION"));
            kind->addItem(QStringLiteral("前置点属性"), QStringLiteral("PRE_POINT"));
            kind->setCurrentIndex(std::max(0, kind->findData(bindingType)));
            kind->setToolTip(QStringLiteral("站点同时有动作属性和前置点属性时，"
                                            "需指定引用来源才能自动同步动作序号"));
            linkedActions->setCellWidget(row, 2, kind);
        };
        for (const QJsonValue& value : object.value(QStringLiteral("linkedActions")).toArray()) {
            const QJsonObject link = value.toObject();
            addLink(link.value(QStringLiteral("pointId")).toString(),
                    link.value(QStringLiteral("actionIndex")).toInt(),
                    link.value(QStringLiteral("bindingType")).toString());
        }
        layout->addWidget(linkedActions);
        auto* linkButtons = new QHBoxLayout();
        auto* add = new QPushButton(QStringLiteral("添加关联"), &dialog);
        auto* remove = new QPushButton(QStringLiteral("删除选中"), &dialog);
        linkButtons->addWidget(add);
        linkButtons->addWidget(remove);
        linkButtons->addStretch();
        connect(add, &QPushButton::clicked, &dialog,
                [addLink]() { addLink(QString(), 0, QString()); });
        connect(remove, &QPushButton::clicked, &dialog, [linkedActions]() {
            if (linkedActions->currentRow() >= 0)
                linkedActions->removeRow(linkedActions->currentRow());
        });
        layout->addLayout(linkButtons);
    }

    auto geometryObject = [](const GeometryFields& fields, const QJsonObject& source) {
        QJsonObject result = source;
        QJsonObject size = result.value(QStringLiteral("size")).toObject();
        size[QStringLiteral("x")] = fields.sizeX->value();
        size[QStringLiteral("y")] = fields.sizeY->value();
        size[QStringLiteral("z")] = fields.sizeZ->value();
        QJsonObject pose = result.value(QStringLiteral("pose")).toObject();
        QJsonObject position = pose.value(QStringLiteral("position")).toObject();
        position[QStringLiteral("x")] = fields.positionX->value();
        position[QStringLiteral("y")] = fields.positionY->value();
        position[QStringLiteral("z")] = fields.positionZ->value();
        pose[QStringLiteral("position")] = position;
        pose[QStringLiteral("yaw")] = fields.yaw->value();
        result[QStringLiteral("shape")] = QStringLiteral("box");
        result[QStringLiteral("size")] = size;
        result[QStringLiteral("pose")] = pose;
        return result;
    };

    const QJsonObject sourceGeometry = object.value(QStringLiteral("geometry")).toObject();
    auto applyGeometryFields = [&](QJsonObject next) {
        next[QStringLiteral("pointId")] = nodeId;
        next[QStringLiteral("pointName")] = nodeName;
        next[QStringLiteral("type")] = type;
        if (geometryFields.sizeX) {
            if (geometryFields.enabled && !geometryFields.enabled->isChecked())
                next.remove(QStringLiteral("geometry"));
            else
                next[QStringLiteral("geometry")] = geometryObject(geometryFields, sourceGeometry);
        }
        return next;
    };

    bool previewActive = false;
    const QUuid previewRowId = QUuid::createUuid();
    auto previewGeometry = [&]() {
        if (!geometryFields.sizeX) return;
        jsonv2::JsonBinding previewBinding;
        if (!jsonv2::JsonMapCodec::decodeBinding(
                applyGeometryFields(object), &previewBinding)) return;
        jsonv2::JsonMapDocument preview = baseDocument;
        if (bindingIndex >= 0) {
            if (bindingIndex >= preview.bindings.size()) return;
            previewBinding.rowId = preview.bindings.at(bindingIndex).rowId;
            preview.bindings[bindingIndex] = previewBinding;
        } else {
            previewBinding.rowId = previewRowId;
            preview.bindings.push_back(previewBinding);
        }
        service_.previewDocument(preview);
        previewActive = true;
    };
    auto restorePreview = [&]() {
        if (!previewActive) return;
        service_.previewDocument(baseDocument);
        previewActive = false;
        if (markerPublisher_) markerPublisher_->publish();
    };
    auto updateApproachPreview = [this, nodeId, approachPreviewEnabled, lateralDistance,
                                  longitudinalDistance, diagonalDistance]() {
        if (!markerPublisher_) return;
        if (!approachPreviewEnabled || !approachPreviewEnabled->isChecked()) {
            markerPublisher_->setApproachPreview();
            return;
        }
        const jsonv2::JsonNode* stockNode = service_.node(nodeId);
        if (!stockNode) {
            markerPublisher_->setApproachPreview();
            return;
        }
        markerPublisher_->setApproachPreview(
            stockApproachPreviewPaths(service_.document(), nodeId, lateralDistance->value(),
                                      longitudinalDistance->value(), diagonalDistance->value()),
            stockNode->floor);
    };
    if (approachPreviewEnabled) {
        connect(approachPreviewEnabled, &QCheckBox::toggled, &dialog,
                [updateApproachPreview](bool) { updateApproachPreview(); });
        const QDoubleSpinBox* approachSpins[] = {
            lateralDistance, longitudinalDistance, diagonalDistance};
        for (const QDoubleSpinBox* spin : approachSpins) {
            connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), &dialog,
                    [updateApproachPreview](double) { updateApproachPreview(); });
        }
    }
    if (geometryFields.sizeX) {
        const QDoubleSpinBox* geometrySpins[] = {
            geometryFields.sizeX, geometryFields.sizeY, geometryFields.sizeZ,
            geometryFields.positionX, geometryFields.positionY,
            geometryFields.positionZ, geometryFields.yaw};
        for (const QDoubleSpinBox* spin : geometrySpins) {
            connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                    &dialog, [previewGeometry](double) { previewGeometry(); });
        }
        if (geometryFields.enabled) {
            connect(geometryFields.enabled, &QCheckBox::toggled,
                    &dialog, [previewGeometry](bool) { previewGeometry(); });
        }
        previewGeometry();
    }

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确定"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    if (type == QStringLiteral("CONNECT")) {
        auto* deploy = buttons->addButton(QStringLiteral("一键部署..."),
                                          QDialogButtonBox::ActionRole);
        connect(deploy, &QPushButton::clicked, &dialog,
                [this, &dialog, nodeId, adjacentNodeIds, restorePreview]() {
            QDialog deployDialog(&dialog);
            deployDialog.setWindowTitle(QStringLiteral("一键部署对接点"));
            auto* deployLayout = new QVBoxLayout(&deployDialog);
            auto* deployForm = new QFormLayout();
            auto* moduleType = new QComboBox(&deployDialog);
            moduleType->addItem(QStringLiteral("门控"), QStringLiteral("door"));
            moduleType->addItem(QStringLiteral("梯控"), QStringLiteral("elevator"));
            auto* code = new QLineEdit(&deployDialog);
            auto* pair = new QComboBox(&deployDialog);
            pair->addItem(QStringLiteral("请选择配对点"), QString());
            for (const QString& candidate : adjacentNodeIds) pair->addItem(candidate, candidate);
            deployForm->addRow(QStringLiteral("设备类型"), moduleType);
            deployForm->addRow(QStringLiteral("设备编码"), code);
            deployForm->addRow(QStringLiteral("门控配对点"), pair);
            deployLayout->addLayout(deployForm);
            auto updatePair = [moduleType, pair](int) {
                pair->setEnabled(moduleType->currentData().toString() == QStringLiteral("door"));
            };
            updatePair(0);
            connect(moduleType, QOverload<int>::of(&QComboBox::currentIndexChanged),
                    &deployDialog, updatePair);
            auto* deployButtons = new QDialogButtonBox(
                QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &deployDialog);
            deployButtons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("部署"));
            deployLayout->addWidget(deployButtons);
            connect(deployButtons, &QDialogButtonBox::accepted, &deployDialog,
                    [this, &deployDialog, &dialog, nodeId, moduleType, code, pair, restorePreview]() {
                QString error;
                if (!service_.deployConnect(nodeId, moduleType->currentData().toString(),
                                            code->text(), pair->currentData().toString(), &error)) {
                    QMessageBox::warning(&deployDialog, QStringLiteral("无法部署"), error);
                    return;
                }
                restorePreview();
                deployDialog.accept();
                dialog.accept();
            });
            connect(deployButtons, &QDialogButtonBox::rejected, &deployDialog, &QDialog::reject);
            DialogPresenter::exec(&deployDialog, &dialog);
        });
    }
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        QJsonObject next = object;
        next[QStringLiteral("pointId")] = nodeId;
        next[QStringLiteral("pointName")] = nodeName;
        next[QStringLiteral("type")] = type;
        if (chargerIp) {
            const QString value = chargerIp->text().trimmed();
            if (value.isEmpty()) next.remove(QStringLiteral("chargerIp"));
            else next[QStringLiteral("chargerIp")] = value;
        }
        if (vehicleIps) {
            const QJsonArray values = csvArray(vehicleIps->text());
            if (values.isEmpty()) next.remove(QStringLiteral("boundVehicleIps"));
            else next[QStringLiteral("boundVehicleIps")] = values;
        }
        if (vehicleNames) {
            const QJsonArray values = csvArray(vehicleNames->text());
            if (values.isEmpty()) next.remove(QStringLiteral("boundVehicleNames"));
            else next[QStringLiteral("boundVehicleNames")] = values;
        }
        if (boundCarports) {
            const QJsonArray values = csvArray(boundCarports->text());
            if (values.isEmpty()) next.remove(QStringLiteral("boundCarports"));
            else next[QStringLiteral("boundCarports")] = values;
        }
        if (actionRulesTable) {
            QJsonArray rules;
            for (int row = 0; row < actionRulesTable->rowCount(); ++row) {
                auto* sourceChoice = qobject_cast<QComboBox*>(actionRulesTable->cellWidget(row, 0));
                auto* targetChoice = qobject_cast<QComboBox*>(actionRulesTable->cellWidget(row, 1));
                auto* editor = qobject_cast<JsonActionListEditor*>(
                    actionRulesTable->cellWidget(row, 2));
                if (!sourceChoice || !targetChoice || !editor) continue;
                QJsonArray actions;
                QString actionError;
                if (!editor->readActions(&actions, &actionError)) {
                    QMessageBox::warning(&dialog, QStringLiteral("属性无效"),
                                         actionError);
                    return;
                }
                QJsonObject rule = QJsonObject::fromVariantMap(
                    sourceChoice->property("sourceRule").toMap());
                rule.remove(QStringLiteral("fromNodeId"));
                rule.remove(QStringLiteral("toNodeId"));
                rule.remove(QStringLiteral("actions"));
                const QString source = sourceChoice->currentData().toString();
                const QString target = targetChoice->currentData().toString();
                if (!source.isEmpty()) rule[QStringLiteral("fromNodeId")] = source;
                if (!target.isEmpty()) rule[QStringLiteral("toNodeId")] = target;
                rule[QStringLiteral("actions")] = actions;
                rules.append(rule);
            }
            if (rules.isEmpty()) {
                QMessageBox::warning(&dialog, QStringLiteral("属性无效"),
                                     QStringLiteral("至少需要一条动作规则。"));
                return;
            }
            next.remove(QStringLiteral("actions"));
            next[QStringLiteral("actionRules")] = rules;
        }
        if (geometryFields.sizeX) {
            if (geometryFields.enabled && !geometryFields.enabled->isChecked()) {
                next.remove(QStringLiteral("geometry"));
            } else {
                if (geometryFields.sizeX->value() <= 0.0 ||
                    geometryFields.sizeY->value() <= 0.0 ||
                    geometryFields.sizeZ->value() <= 0.0) {
                    QMessageBox::warning(&dialog, QStringLiteral("属性无效"),
                        QStringLiteral("geometry 的长度、宽度和高度必须全部大于零。"));
                    return;
                }
                next[QStringLiteral("geometry")] = geometryObject(
                    geometryFields, sourceGeometry);
            }
        }
        if (type == QStringLiteral("CONNECT")) {
            next.remove(QStringLiteral("enabled"));
            next.remove(QStringLiteral("actionType"));
            next.remove(QStringLiteral("actionMode"));
            next.remove(QStringLiteral("actions"));
            next.remove(QStringLiteral("actionRules"));
        } else {
            if (enabled) next[QStringLiteral("enabled")] = enabled->isChecked();
            if (actionType) next[QStringLiteral("actionType")] = actionType->value();
            if (actionMode) next[QStringLiteral("actionMode")] = actionMode->value();
        }
        if (walkRequest) next[QStringLiteral("walkRequest")] = walkRequest->value();
        if (modules) {
            QJsonArray values;
            for (int row = 0; row < modules->rowCount(); ++row) {
                const QString code = modules->item(row, 0)
                    ? modules->item(row, 0)->text().trimmed() : QString();
                auto* moduleType = qobject_cast<QComboBox*>(modules->cellWidget(row, 1));
                if (type == QStringLiteral("CONNECT") && (code.isEmpty() || !moduleType)) {
                    QMessageBox::warning(&dialog, QStringLiteral("属性无效"),
                                         QStringLiteral("CONNECT 模块必须提供编码和类型。"));
                    return;
                }
                auto* geometryButton = type == QStringLiteral("CONNECT")
                    ? qobject_cast<QPushButton*>(modules->cellWidget(row, 2)) : nullptr;
                QJsonObject module = moduleType
                    ? QJsonObject::fromVariantMap(moduleType->property("sourceModule").toMap())
                    : QJsonObject();
                module[QStringLiteral("code")] = code;
                module[QStringLiteral("type")] = moduleType
                    ? moduleType->currentText() : QStringLiteral("sensor");
                if (geometryButton) {
                    const QJsonObject geometry = QJsonObject::fromVariantMap(
                        geometryButton->property("geometry").toMap());
                    if (geometry.isEmpty()) module.remove(QStringLiteral("geometry"));
                    else module[QStringLiteral("geometry")] = geometry;
                } else {
                    module.remove(QStringLiteral("geometry"));
                }
                if (type == QStringLiteral("CONNECT")) {
                    auto* role = qobject_cast<QComboBox*>(modules->cellWidget(row, 3));
                    auto* actions = qobject_cast<QPushButton*>(modules->cellWidget(row, 4));
                    const QString moduleKind = module.value(QStringLiteral("type")).toString();
                    module.remove(QStringLiteral("connectRole"));
                    module.remove(QStringLiteral("actions"));
                    if (moduleKind == QStringLiteral("elevator") && role &&
                        !role->currentData().toString().isEmpty()) {
                        module[QStringLiteral("connectRole")] = role->currentData().toString();
                    }
                    if (actions) {
                        QJsonArray actionValues = QJsonArray::fromVariantList(
                            actions->property("actions").toList());
                        for (int actionIndex = 0; actionIndex < actionValues.size(); ++actionIndex) {
                            QJsonObject action = actionValues.at(actionIndex).toObject();
                            if (moduleKind != QStringLiteral("elevator"))
                                action.remove(QStringLiteral("doorMode"));
                            actionValues[actionIndex] = action;
                        }
                        if (!actionValues.isEmpty()) module[QStringLiteral("actions")] = actionValues;
                    }
                } else {
                    module.remove(QStringLiteral("connectRole"));
                    module.remove(QStringLiteral("actions"));
                }
                values.append(module);
            }
            next[QStringLiteral("modules")] = values;
        }
        if (shelfName) {
            QJsonObject stock = next.value(QStringLiteral("stockProperties")).toObject();
            const QString shelfNameValue = shelfName->text().trimmed();
            const QString shelfCodeValue = shelfCode->text().trimmed();
            if (shelfNameValue.isEmpty()) stock.remove(QStringLiteral("shelfName"));
            else stock[QStringLiteral("shelfName")] = shelfNameValue;
            if (shelfCodeValue.isEmpty()) stock.remove(QStringLiteral("shelfCode"));
            else stock[QStringLiteral("shelfCode")] = shelfCodeValue;
            if (stock.contains(QStringLiteral("maxLoad")) || maxLoad->value() != 0.0)
                stock[QStringLiteral("maxLoad")] = maxLoad->value();
            else
                stock.remove(QStringLiteral("maxLoad"));
            if (stock.contains(QStringLiteral("storageHeight")) || storageHeight->value() != 0.0)
                stock[QStringLiteral("storageHeight")] = storageHeight->value();
            else
                stock.remove(QStringLiteral("storageHeight"));
            stock.remove(QStringLiteral("length"));
            stock.remove(QStringLiteral("width"));
            stock.remove(QStringLiteral("height"));
            stock.remove(QStringLiteral("passageWidth"));
            if (approachProfileEnabled && approachProfileEnabled->isChecked()) {
                stock[QStringLiteral("approachProfile")] = QJsonObject{
                    {QStringLiteral("lateralDistance"), lateralDistance->value()},
                    {QStringLiteral("longitudinalDistance"), longitudinalDistance->value()},
                    {QStringLiteral("diagonalLongitudinalDistance"), diagonalDistance->value()}};
            } else {
                stock.remove(QStringLiteral("approachProfile"));
            }
            QJsonObject group = stock.value(QStringLiteral("actionGroup")).toObject();
            if (group.contains(QStringLiteral("liftSpeed")) || liftSpeed->value() != 0.0)
                group[QStringLiteral("liftSpeed")] = liftSpeed->value();
            else
                group.remove(QStringLiteral("liftSpeed"));
            if (group.contains(QStringLiteral("lowerSpeed")) || lowerSpeed->value() != 0.0)
                group[QStringLiteral("lowerSpeed")] = lowerSpeed->value();
            else
                group.remove(QStringLiteral("lowerSpeed"));
            if (group.contains(QStringLiteral("liftHeight")) || liftHeight->value() != 0.0)
                group[QStringLiteral("liftHeight")] = liftHeight->value();
            else
                group.remove(QStringLiteral("liftHeight"));
            if (group.isEmpty()) stock.remove(QStringLiteral("actionGroup"));
            else stock[QStringLiteral("actionGroup")] = group;
            next[QStringLiteral("stockProperties")] = stock;
            QJsonArray links;
            for (int row = 0; linkedActions && row < linkedActions->rowCount(); ++row) {
                const QString pointId = linkedActions->item(row, 0)
                    ? linkedActions->item(row, 0)->text().trimmed() : QString();
                auto* index = qobject_cast<QSpinBox*>(linkedActions->cellWidget(row, 1));
                auto* kind = qobject_cast<QComboBox*>(linkedActions->cellWidget(row, 2));
                if (!pointId.isEmpty() && index) {
                    QJsonObject link{{QStringLiteral("pointId"), pointId},
                                     {QStringLiteral("actionIndex"), index->value()}};
                    const QString bindingType = kind ? kind->currentData().toString() : QString();
                    if (!bindingType.isEmpty()) link[QStringLiteral("bindingType")] = bindingType;
                    links.append(link);
                }
            }
            if (links.isEmpty()) next.remove(QStringLiteral("linkedActions"));
            else next[QStringLiteral("linkedActions")] = links;
        }
        QString error;
        restorePreview();

        // 动作顺序/数量变化后，同步调整引用该动作点的库位 actionIndex（位置下标）。
        QVector<int> remapIndices;
        QVector<QJsonObject> remapObjects;
        QStringList removedLinks;
        int remappedLinks = 0;
        QString manualCheckNote;
        if (actionRulesTable && bindingIndex >= 0) {
            QString currentRuleKey;
            if (auto* sourceChoice = qobject_cast<QComboBox*>(
                    actionRulesTable->cellWidget(0, 0))) {
                auto* targetChoice = qobject_cast<QComboBox*>(
                    actionRulesTable->cellWidget(0, 1));
                currentRuleKey = sourceChoice->currentData().toString() + QLatin1Char('\n') +
                    (targetChoice ? targetChoice->currentData().toString() : QString());
            }
            auto* editor = actionRulesTable->rowCount() == 1
                ? qobject_cast<JsonActionListEditor*>(actionRulesTable->cellWidget(0, 2))
                : nullptr;
            if (editor && currentRuleKey == initialRuleKey && !initialActionIds.isEmpty()) {
                const QVector<QUuid> currentIds = editor->actionIds();
                QHash<QUuid, int> newIndexById;
                for (int i = 0; i < currentIds.size(); ++i)
                    newIndexById.insert(currentIds.at(i), i);
                QVector<int> oldToNewIndex;
                oldToNewIndex.reserve(initialActionIds.size());
                int matchedIds = 0;
                for (const QUuid& id : initialActionIds) {
                    const int mapped = newIndexById.value(id, -1);
                    if (mapped >= 0) ++matchedIds;
                    oldToNewIndex.push_back(mapped);
                }
                // 一个旧 id 都找不到说明规则行已被重建（如规则交换后删行），
                // 此时「全部映射为 -1」并不代表动作被删除，不能据此移除引用。
                const bool sameLineage = matchedIds > 0;
                bool indexChanged = oldToNewIndex.size() != currentIds.size();
                for (int i = 0; !indexChanged && i < oldToNewIndex.size(); ++i)
                    indexChanged = oldToNewIndex.at(i) != i;
                if (sameLineage && indexChanged) {
                    const QVector<jsonv2::JsonBinding>& bindings = service_.document().bindings;
                    for (int i = 0; i < bindings.size(); ++i) {
                        if (i == bindingIndex) continue;
                        const auto* stock =
                            std::get_if<jsonv2::JsonStockBinding>(&bindings.at(i).payload);
                        if (!stock) continue;
                        bool references = false;
                        for (const jsonv2::JsonLinkedAction& link : stock->linkedActions) {
                            if (link.pointId != nodeId) continue;
                            // 只处理明确属于当前绑定类型的引用；未标注类型的旧引用
                            // 仅在该点只有这一条动作类绑定时才跟随。
                            if (link.bindingType == type ||
                                (link.bindingType.isEmpty() && legacyRemapApplies)) {
                                references = true;
                                break;
                            }
                        }
                        if (!references) continue;
                        const jsonv2::LinkedActionRemapResult remapped =
                            jsonv2::remapLinkedActionIndices(
                                jsonv2::JsonMapCodec::encodeBinding(bindings.at(i)), nodeId,
                                type, legacyRemapApplies, oldToNewIndex);
                        if (!remapped.changed()) continue;
                        remappedLinks += remapped.updated;
                        for (const QString& item : remapped.removed)
                            removedLinks.push_back(
                                QStringLiteral("%1（库位 %2）").arg(item, bindings.at(i).pointId));
                        remapIndices.push_back(i);
                        remapObjects.push_back(remapped.object);
                    }
                    if (ambiguousReferenceCount > 0) {
                        manualCheckNote = QStringLiteral(
                            "另有 %1 个库位的引用未标注属性类型，保存时未自动调整，请手动核对。")
                            .arg(ambiguousReferenceCount);
                    }
                } else if (!sameLineage && linkedReferenceCount > 0) {
                    manualCheckNote = QStringLiteral(
                        "规则行已被重建，动作身份无法对应，库位动作序号未自动调整，请手动核对。");
                }
            } else if (linkedReferenceCount > 0) {
                manualCheckNote =
                    QStringLiteral("该动作点有多条规则或更换了来源方向，库位动作序号无法自动调整，请手动核对。");
            }
        }

        // 批量模式：为每个站点生成各自的属性对象（库位名称/编号默认取站点名）
        QVector<QJsonObject> batchObjects;
        if (batch) {
            batchObjects.reserve(targets.size());
            for (const QString& targetId : targets) {
                const jsonv2::JsonNode* targetNode = service_.node(targetId);
                QJsonObject targetObject = next;
                targetObject[QStringLiteral("pointId")] = targetId;
                targetObject[QStringLiteral("pointName")] = targetNode ? targetNode->name : QString();
                if (type == QStringLiteral("STOCK")) {
                    QJsonObject stock = targetObject.value(QStringLiteral("stockProperties")).toObject();
                    const QString fallback = targetNode ? targetNode->name : QString();
                    const QString name = stockNameManuallyEdited
                        ? shelfName->text().trimmed() : fallback;
                    const QString code = stockCodeManuallyEdited
                        ? shelfCode->text().trimmed() : name;
                    if (name.isEmpty()) stock.remove(QStringLiteral("shelfName"));
                    else stock[QStringLiteral("shelfName")] = name;
                    if (code.isEmpty()) stock.remove(QStringLiteral("shelfCode"));
                    else stock[QStringLiteral("shelfCode")] = code;
                    targetObject[QStringLiteral("stockProperties")] = stock;
                }
                batchObjects.push_back(targetObject);
            }
        }

        bool applied = false;
        if (batch) {
            // 一次文档变更完成“已存在则覆盖、缺失则新增”，保证只有一条撤销记录
            applied = service_.upsertBindings(
                batchObjects,
                QStringLiteral("批量设置 %1 个站点的库位属性").arg(targets.size()),
                &error);
        } else if (!remapIndices.isEmpty()) {
            QVector<int> indices = remapIndices;
            QVector<QJsonObject> objects = remapObjects;
            indices.push_back(bindingIndex);
            objects.push_back(next);
            applied = service_.replaceBindings(
                indices, objects,
                QStringLiteral("修改站点 %1 的 %2 属性").arg(nodeId, type), &error);
        } else {
            applied = bindingIndex < 0
                ? service_.addBinding(next, nullptr, &error)
                : service_.replaceRecord(QStringLiteral("bindings.json"), bindingIndex, next,
                                         QStringLiteral("修改站点 %1 的 %2 属性").arg(nodeId, type),
                                         &error);
        }
        if (!applied) {
            previewGeometry();
            QMessageBox::warning(&dialog, QStringLiteral("属性无效"),
                error.isEmpty() ? QStringLiteral("无法保存当前属性。") : error);
            return;
        }
        if (!removedLinks.isEmpty()) {
            QMessageBox::warning(&dialog, QStringLiteral("引用已同步"),
                QStringLiteral("以下库位引用指向的动作已被删除，引用一并移除：\n%1")
                    .arg(removedLinks.join(QLatin1Char('\n'))));
            if (!manualCheckNote.isEmpty())
                QMessageBox::information(&dialog, QStringLiteral("需要手动核对"), manualCheckNote);
        } else if (remappedLinks > 0) {
            QString text = QStringLiteral("已同步更新 %1 处库位动作序号。").arg(remappedLinks);
            if (!manualCheckNote.isEmpty()) text += QLatin1Char('\n') + manualCheckNote;
            QMessageBox::information(&dialog, QStringLiteral("引用已同步"), text);
        } else if (!manualCheckNote.isEmpty()) {
            QMessageBox::information(&dialog, QStringLiteral("需要手动核对"), manualCheckNote);
        }
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&dialog, &QDialog::rejected, &dialog, restorePreview);
    connect(&dialog, QOverload<int>::of(&QDialog::finished), &dialog, [this](int) {
        if (markerPublisher_) markerPublisher_->setApproachPreview();
    });
    outerLayout->addWidget(buttons);
    QWidget* const owner = DialogPresenter::ownerFor(this);
    const QRect ownerFrame = owner ? owner->frameGeometry() : frameGeometry();
    const QPoint initialPosition(
        ownerFrame.right() - dialog.width() - 24,
        ownerFrame.top() + 72);
    DialogPresenter::execDetachedAt(&dialog, this, initialPosition);
    restorePreview();
    if (markerPublisher_) markerPublisher_->setApproachPreview();
}

void JsonEditorWidget::showCreateZoneDialog(const QStringList& nodeIds,
                                            bool polygonSelection) {
    if (nodeIds.isEmpty()) return;
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("新建关联区域并添加站点"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout();
    auto* name = new QLineEdit(&dialog);
    auto* type = new QComboBox(&dialog);
    const QList<QPair<QString, QString>> types{
        {QStringLiteral("通用区域"), QStringLiteral("GENERIC")},
        {QStringLiteral("关联点"), QStringLiteral("KEYPOINT")},
        {QStringLiteral("存储区"), QStringLiteral("STORAGE")},
        {QStringLiteral("停车区"), QStringLiteral("PARKING")},
        {QStringLiteral("充电区"), QStringLiteral("CHARGING")},
        {QStringLiteral("限制区"), QStringLiteral("RESTRICTED")},
        {QStringLiteral("限速区"), QStringLiteral("SPEED_LIMIT")},
        {QStringLiteral("窄通道"), QStringLiteral("NARROW")},
        {QStringLiteral("入口区"), QStringLiteral("ENTRY")},
        {QStringLiteral("出口区"), QStringLiteral("EXIT")},
        {QStringLiteral("工作区"), QStringLiteral("WORKSPACE")}};
    for (const auto& item : types) type->addItem(item.first, item.second);
    auto* zoneSubType = new QComboBox(&dialog);
    form->addRow(QStringLiteral("区域名称"), name);
    form->addRow(QStringLiteral("区域类型"), type);
    form->addRow(QStringLiteral("区域子类型"), zoneSubType);
    QWidget* const zoneSubTypeLabel = form->labelForField(zoneSubType);
    const auto updateZoneSubTypeOptions = [type, zoneSubType, zoneSubTypeLabel]() {
        const QString zoneType = type->currentData().toString();
        zoneSubType->clear();
        if (zoneType == QStringLiteral("GENERIC")) {
            zoneSubType->addItem(QStringLiteral("公共区域"), QStringLiteral("PUBLIC_RESTRICTED"));
            zoneSubType->addItem(QStringLiteral("关联区域"), QStringLiteral("ZONE_RESTRICTED"));
            zoneSubType->addItem(QStringLiteral("避让区"), QStringLiteral("DEADLOCK_AVOID"));
        } else if (zoneType == QStringLiteral("WORKSPACE")) {
            zoneSubType->addItem(QStringLiteral("工作区域"), QStringLiteral("WORKSPACE"));
            zoneSubType->addItem(QStringLiteral("暂存区"), QStringLiteral("STAGING"));
        }
        const bool hasSubTypes = zoneType == QStringLiteral("GENERIC") ||
                                 zoneType == QStringLiteral("WORKSPACE");
        zoneSubType->setVisible(hasSubTypes);
        if (zoneSubTypeLabel) zoneSubTypeLabel->setVisible(hasSubTypes);
    };
    updateZoneSubTypeOptions();
    connect(type, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog,
            [updateZoneSubTypeOptions](int) { updateZoneSubTypeOptions(); });
    layout->addLayout(form);
    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确定"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        if (name->text().trimmed().isEmpty()) {
            QMessageBox::information(&dialog, QStringLiteral("区域名称为空"),
                                     QStringLiteral("请输入区域名称。"));
            return;
        }
        const QString zoneName = name->text().trimmed();
        for (const jsonv2::JsonZone& zone : service_.document().zones) {
            if (zone.name.trimmed() == zoneName) {
                QMessageBox::warning(&dialog, QStringLiteral("区域名称重复"),
                                     QStringLiteral("区域名称“%1”已存在，请重新输入。")
                                         .arg(zoneName));
                name->setFocus(Qt::OtherFocusReason);
                name->selectAll();
                return;
            }
        }
        const QString zoneType = type->currentData().toString();
        QStringList zoneSubTypes;
        if (zoneType == QStringLiteral("GENERIC") ||
            zoneType == QStringLiteral("WORKSPACE")) {
            zoneSubTypes = QStringList{zoneSubType->currentData().toString()};
        } else if (zoneType == QStringLiteral("KEYPOINT")) {
            zoneSubTypes = QStringList{QStringLiteral("ASSOCIATED")};
        }
        const QString memberType =
            polygonSelection && nodeIds.size() >= 3
                ? QStringLiteral("polygon") : QStringLiteral("node_group");
        if (service_.createZoneWithNodes(name->text(), zoneType,
                                         zoneSubTypes, nodeIds, memberType))
            dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    DialogPresenter::exec(&dialog, this);
}

void JsonEditorWidget::showMapContextMenu(const QPointF& world, const QPoint& globalPos) {
    const QString clicked = nodeAt(world);
    if (!clicked.isEmpty() && !selectedNodeIds_.contains(clicked)) {
        setSelectedNodes(QStringList{clicked});
    }
    QMenu menu(this);
    const QString menuStyle = QStringLiteral(
        "QMenu { background: #404040; color: white; border: 1px solid #666; }"
        "QMenu::item:selected { background: #505050; }"
        "QMenu::separator { background: #666; height: 1px; }");
    menu.setStyleSheet(menuStyle);
    const bool writable = workspace_.hasDocument();
    QAction* addNode = menu.addAction(QStringLiteral("在此添加站点"));
    addNode->setEnabled(writable);
    connect(addNode, &QAction::triggered, this, [this, world]() { addNodeAt(world); });

    const QStringList selected = selectedNodeIds_;
    if (selected.isEmpty()) {
        menu.exec(globalPos);
        return;
    }
    menu.addSeparator();
    const QVector<int> associated = associatedEdgeIndices(selected, false);
    const QVector<int> between = associatedEdgeIndices(selected, true);

    auto deleteEdges = [this](const QVector<int>& indices) {
        if (indices.isEmpty()) return;
        if (QMessageBox::question(
                this, QStringLiteral("删除路径"),
                QStringLiteral("确认删除 %1 条路径？").arg(indices.size()),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
            != QMessageBox::Yes) return;
        if (service_.deleteEdges(indices)) {
            activeCurveEdge_ = -1;
            canvas_->setCurveControlModeActive(false);
            markerPublisher_->setActiveCurveEdge(-1);
        }
    };
    auto populateEdgeActions = [this, &menuStyle](
        QMenu* target, const QVector<int>& indices,
        const std::function<void(int)>& callback) {
        target->setStyleSheet(menuStyle);
        if (indices.isEmpty()) {
            target->addAction(QStringLiteral("(无路径)"))->setEnabled(false);
            return;
        }
        for (int index : indices) {
            QAction* action = target->addAction(edgeMenuText(index));
            connect(action, &QAction::triggered, this, [callback, index]() { callback(index); });
        }
    };

    QMenu* deleteMenu = menu.addMenu(QStringLiteral("删除"));
    deleteMenu->setStyleSheet(menuStyle);
    QAction* deleteStations = deleteMenu->addAction(
        selected.size() == 1 ? QStringLiteral("删除站点及关联数据")
                             : QStringLiteral("删除选中站点及关联数据"));
    deleteStations->setEnabled(writable);
    connect(deleteStations, &QAction::triggered, this,
            [this]() { deleteSelectedNodes(); });
    QAction* deleteAllPaths = deleteMenu->addAction(
        QStringLiteral("删除全部关联路径（%1 条）").arg(associated.size()));
    deleteAllPaths->setEnabled(writable && !associated.isEmpty());
    connect(deleteAllPaths, &QAction::triggered, this,
            [deleteEdges, associated]() { deleteEdges(associated); });
    if (selected.size() == 1) {
        QVector<int> outgoing;
        QVector<int> incoming;
        const QString nodeId = selected.front();
        for (int index : associated) {
            const jsonv2::JsonEdge& edge = service_.document().edges.at(index);
            if (edge.from == nodeId) outgoing.push_back(index);
            if (edge.to == nodeId) incoming.push_back(index);
        }
        QMenu* outgoingMenu = deleteMenu->addMenu(QStringLiteral("删除出站路径"));
        populateEdgeActions(outgoingMenu, outgoing,
            [deleteEdges](int index) { deleteEdges(QVector<int>{index}); });
        QMenu* incomingMenu = deleteMenu->addMenu(QStringLiteral("删除入站路径"));
        populateEdgeActions(incomingMenu, incoming,
            [deleteEdges](int index) { deleteEdges(QVector<int>{index}); });
    } else {
        QAction* deleteBetween = deleteMenu->addAction(
            QStringLiteral("删除选中站点间路径（%1 条）").arg(between.size()));
        deleteBetween->setEnabled(writable && !between.isEmpty());
        connect(deleteBetween, &QAction::triggered, this,
                [deleteEdges, between]() { deleteEdges(between); });
    }

    menu.addSeparator();
    QMenu* modifyMenu = menu.addMenu(QStringLiteral("修改"));
    modifyMenu->setStyleSheet(menuStyle);
    if (selected.size() == 1) {
        const QString nodeId = selected.front();
        QAction* nodeProperties = modifyMenu->addAction(QStringLiteral("修改站点属性..."));
        nodeProperties->setEnabled(writable);
        connect(nodeProperties, &QAction::triggered, this, [this, nodeId]() {
            const QMap<QString, int> index = service_.document().nodeIndex();
            showRecordPropertyDialog(QStringLiteral("nodes.json"), index.value(nodeId, -1),
                                     QStringLiteral("修改站点 %1").arg(nodeId),
                                     QStringLiteral("修改站点 %1 属性").arg(nodeId));
        });
        bool stockBinding = false;
        for (const jsonv2::JsonBinding& binding : service_.document().bindings) {
            if (binding.pointId == nodeId && binding.type == QStringLiteral("STOCK")) {
                stockBinding = true;
                break;
            }
        }
        if (stockBinding) {
            QAction* alignPrePoint = modifyMenu->addAction(
                QStringLiteral("按库位 yaw 调整进库前点"));
            alignPrePoint->setEnabled(writable);
            connect(alignPrePoint, &QAction::triggered, this,
                    [this]() { alignSelectedPrePointToStockYaw(); });
        }
    } else {
        QAction* floorAction = modifyMenu->addAction(QStringLiteral("修改楼层..."));
        floorAction->setEnabled(writable);
        connect(floorAction, &QAction::triggered, this, [this, selected]() {
            bool ok = false;
            const int floor = QInputDialog::getInt(
                this, QStringLiteral("修改楼层"), QStringLiteral("目标楼层"),
                floorCombo_->currentData().toInt(), -1000000, 1000000, 1, &ok);
            if (ok) service_.setNodesFloor(selected, floor);
        });

        QAction* editBetween = modifyMenu->addAction(
            QStringLiteral("修改选中站点间路径...（%1 条）").arg(between.size()));
        editBetween->setEnabled(writable && !between.isEmpty());
        connect(editBetween, &QAction::triggered, this,
                [this, between]() {
                    showBatchEdgeEditDialog(between, QStringLiteral("选中点之间路径"));
                });

    }
    QMenu* pathProperties = modifyMenu->addMenu(
        selected.size() == 1 ? QStringLiteral("逐条修改关联路径")
                             : QStringLiteral("逐条修改选中站点间路径"));
    populateEdgeActions(pathProperties, selected.size() == 1 ? associated : between,
        [this](int index) {
            showRecordPropertyDialog(QStringLiteral("edges.json"), index,
                                     QStringLiteral("修改路径：%1").arg(edgeMenuText(index)),
                                     QStringLiteral("修改路径属性"));
        });

    if (selected.size() == 1) {
        menu.addSeparator();
        const QString nodeId = selected.front();
        QMenu* attributes = menu.addMenu(QStringLiteral("属性操作"));
        attributes->setStyleSheet(menuStyle);
        QMenu* addAttribute = attributes->addMenu(QStringLiteral("添加属性"));
        addAttribute->setStyleSheet(menuStyle);
        const QList<QPair<QString, QString>> types{
            {QStringLiteral("动作属性..."), QStringLiteral("ACTION")},
            {QStringLiteral("前置点属性..."), QStringLiteral("PRE_POINT")},
            {QStringLiteral("充电点属性..."), QStringLiteral("CHARGE")},
            {QStringLiteral("停止点属性..."), QStringLiteral("STOP")},
            {QStringLiteral("识别点属性..."), QStringLiteral("DETECT")},
            {QStringLiteral("对接点属性..."), QStringLiteral("CONNECT")},
            {QStringLiteral("等待点属性..."), QStringLiteral("WAIT")},
            {QStringLiteral("库位属性..."), QStringLiteral("STOCK")}};
        for (const auto& type : types) {
            QAction* action = addAttribute->addAction(type.first);
            action->setEnabled(writable);
            connect(action, &QAction::triggered, this,
                    [this, nodeId, type]() {
                        showNewBindingDialog(nodeId, type.second,
                                             QStringLiteral("添加%1").arg(type.first));
                    });
        }
        QVector<int> bindingIndices;
        for (int index = 0; index < service_.document().bindings.size(); ++index) {
            if (service_.document().bindings.at(index).pointId == nodeId)
                bindingIndices.push_back(index);
        }
        QMenu* modifyAttribute = attributes->addMenu(QStringLiteral("修改属性"));
        modifyAttribute->setStyleSheet(menuStyle);
        QMenu* removeAttribute = attributes->addMenu(QStringLiteral("删除属性"));
        removeAttribute->setStyleSheet(menuStyle);
        if (bindingIndices.isEmpty()) {
            modifyAttribute->addAction(QStringLiteral("(无属性)"))->setEnabled(false);
            removeAttribute->addAction(QStringLiteral("(无属性)"))->setEnabled(false);
        }
        const QMap<QString, QString> typeNames{
            {QStringLiteral("ACTION"), QStringLiteral("动作点")},
            {QStringLiteral("PRE_POINT"), QStringLiteral("前置点")},
            {QStringLiteral("CHARGE"), QStringLiteral("充电点")},
            {QStringLiteral("STOP"), QStringLiteral("停止点")},
            {QStringLiteral("DETECT"), QStringLiteral("识别点")},
            {QStringLiteral("CONNECT"), QStringLiteral("对接点")},
            {QStringLiteral("WAIT"), QStringLiteral("等待点")},
            {QStringLiteral("STOCK"), QStringLiteral("库位点")}};
        for (int index : bindingIndices) {
            const jsonv2::JsonBinding& binding = service_.document().bindings.at(index);
            const QString label = QStringLiteral("%1  #%2")
                .arg(typeNames.value(binding.type, binding.type)).arg(index + 1);
            QAction* modify = modifyAttribute->addAction(label + QStringLiteral("..."));
            connect(modify, &QAction::triggered, this,
                    [this, index, label, nodeId, bindingType = binding.type]() {
                showBindingDialog(nodeId, bindingType, index,
                                  QStringLiteral("修改%1").arg(label));
            });
            QAction* remove = removeAttribute->addAction(label);
            remove->setEnabled(writable);
            connect(remove, &QAction::triggered, this, [this, index, label]() {
                if (QMessageBox::question(
                        this, QStringLiteral("删除属性"),
                        QStringLiteral("确认删除 %1？").arg(label),
                        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
                    == QMessageBox::Yes) {
                    service_.deleteBindings(QVector<int>{index});
                }
            });
        }
    }

    if (selected.size() >= 2) {
        menu.addSeparator();
        // 属性操作：多选下仅提供库位属性，复用单点库位对话框
        QMenu* attributes = menu.addMenu(QStringLiteral("属性操作"));
        attributes->setStyleSheet(menuStyle);
        QVector<int> stockIndices;
        for (int index = 0; index < service_.document().bindings.size(); ++index) {
            const jsonv2::JsonBinding& binding = service_.document().bindings.at(index);
            if (binding.type == QStringLiteral("STOCK") && selected.contains(binding.pointId))
                stockIndices.push_back(index);
        }
        QMenu* addAttribute = attributes->addMenu(QStringLiteral("添加属性"));
        addAttribute->setStyleSheet(menuStyle);
        QAction* addStock = addAttribute->addAction(QStringLiteral("库位属性..."));
        addStock->setEnabled(writable);
        const QString headNodeId = selected.front();
        connect(addStock, &QAction::triggered, this, [this, headNodeId, selected]() {
            showBindingDialog(headNodeId, QStringLiteral("STOCK"), -1,
                              QStringLiteral("批量添加库位属性"), selected);
        });
        QMenu* modifyAttribute = attributes->addMenu(QStringLiteral("修改属性"));
        modifyAttribute->setStyleSheet(menuStyle);
        QMenu* removeAttribute = attributes->addMenu(QStringLiteral("删除属性"));
        removeAttribute->setStyleSheet(menuStyle);
        if (stockIndices.isEmpty()) {
            modifyAttribute->addAction(QStringLiteral("(无库位属性)"))->setEnabled(false);
            removeAttribute->addAction(QStringLiteral("(无库位属性)"))->setEnabled(false);
        } else {
            QAction* modifyStock = modifyAttribute->addAction(
                QStringLiteral("库位属性...（%1 个站点）").arg(stockIndices.size()));
            modifyStock->setEnabled(writable);
            connect(modifyStock, &QAction::triggered, this, [this, stockIndices]() {
                // 以第一个已配置库位的站点作为模板，只作用于已有库位属性的站点
                QStringList modifyTargets;
                for (int index : stockIndices) {
                    const QString id = service_.document().bindings.at(index).pointId;
                    if (!modifyTargets.contains(id)) modifyTargets.push_back(id);
                }
                if (modifyTargets.isEmpty()) return;
                int templateIndex = -1;
                for (int index = 0; index < service_.document().bindings.size(); ++index) {
                    const jsonv2::JsonBinding& binding = service_.document().bindings.at(index);
                    if (binding.type == QStringLiteral("STOCK") &&
                        binding.pointId == modifyTargets.front()) {
                        templateIndex = index;
                        break;
                    }
                }
                if (templateIndex < 0) return;
                showBindingDialog(modifyTargets.front(), QStringLiteral("STOCK"),
                                  templateIndex,
                                  modifyTargets.size() > 1 ? QStringLiteral("批量修改库位属性")
                                                           : QStringLiteral("修改库位属性"),
                                  modifyTargets);
            });
            QAction* removeStock = removeAttribute->addAction(
                QStringLiteral("库位属性（%1 个站点）").arg(stockIndices.size()));
            removeStock->setEnabled(writable);
            connect(removeStock, &QAction::triggered, this, [this, stockIndices]() {
                if (QMessageBox::question(
                        this, QStringLiteral("删除库位属性"),
                        QStringLiteral("确认删除选中站点的 %1 个库位属性？").arg(stockIndices.size()),
                        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
                    == QMessageBox::Yes) {
                    service_.deleteBindings(stockIndices);
                }
            });
        }

        menu.addSeparator();
        QMenu* pathMenu = menu.addMenu(QStringLiteral("路径操作"));
        pathMenu->setStyleSheet(menuStyle);
        if (selected.size() == 2) {
            QAction* addPath = pathMenu->addAction(QStringLiteral("创建直线路径"));
            addPath->setEnabled(writable);
            connect(addPath, &QAction::triggered, this,
                    [this]() { createEdgeFromSelection(false); });
        }
        QAction* editCurve = pathMenu->addAction(
            between.isEmpty() ? QStringLiteral("创建曲线路径...")
                              : QStringLiteral("编辑为曲线路径..."));
        editCurve->setEnabled(writable);
        connect(editCurve, &QAction::triggered, this,
                [this]() { showCurveEditor(); });
    }

    menu.addSeparator();
    QMenu* regionMenu = menu.addMenu(QStringLiteral("关联区域"));
    regionMenu->setStyleSheet(menuStyle);
    QMenu* addToRegion = regionMenu->addMenu(QStringLiteral("添加到区域"));
    addToRegion->setStyleSheet(menuStyle);
    QMenu* removeFromRegion = regionMenu->addMenu(QStringLiteral("从区域移除"));
    removeFromRegion->setStyleSheet(menuStyle);
    QMenu* removeEntireRegion = regionMenu->addMenu(QStringLiteral("移除整个区域"));
    removeEntireRegion->setStyleSheet(menuStyle);
    int addableZones = 0;
    int removableZones = 0;
    for (const jsonv2::JsonZone& zone : service_.document().zones) {
        int selectedInZone = 0;
        for (const QString& id : selected) {
            bool present = false;
            for (const jsonv2::JsonZoneMember& member : zone.members) {
                if (member.type == QStringLiteral("node_group") &&
                    member.nodes.contains(id)) {
                    present = true;
                    break;
                }
            }
            if (present) ++selectedInZone;
        }
        const QString label = QStringLiteral("%1 (%2)").arg(zone.name, zone.id);
        QAction* deleteZone = removeEntireRegion->addAction(label);
        deleteZone->setProperty("danger", true);
        deleteZone->setEnabled(writable);
        connect(deleteZone, &QAction::triggered, this,
                [this, zoneId = zone.id]() { service_.deleteZone(zoneId); });
        if (selectedInZone < selected.size()) {
            ++addableZones;
            QAction* action = addToRegion->addAction(label);
            action->setEnabled(writable);
            connect(action, &QAction::triggered, this,
                    [this, selected, zoneId = zone.id]() {
                        service_.addNodesToZone(selected, zoneId);
                    });
        }
        if (selectedInZone > 0) {
            ++removableZones;
            QAction* action = removeFromRegion->addAction(label);
            action->setEnabled(writable);
            connect(action, &QAction::triggered, this,
                    [this, selected, zoneId = zone.id]() {
                        service_.removeNodesFromZone(selected, zoneId);
                    });
        }
    }
    if (addableZones == 0) addToRegion->addAction(QStringLiteral("(无可添加区域)"))->setEnabled(false);
    if (removableZones == 0) removeFromRegion->addAction(QStringLiteral("(未关联区域)"))->setEnabled(false);
    if (removeEntireRegion->actions().isEmpty()) {
        removeEntireRegion->addAction(QStringLiteral("(无可移除区域)"))->setEnabled(false);
    }
    QAction* createZone = regionMenu->addAction(QStringLiteral("新建关联区域并添加..."));
    createZone->setEnabled(writable);
    const bool polygonSelection = selectionFromBox_ && selected.size() >= 3;
    connect(createZone, &QAction::triggered, this,
            [this, selected, polygonSelection]() {
                showCreateZoneDialog(selected, polygonSelection);
            });

    menu.exec(globalPos);
}

void JsonEditorWidget::resetMapInteraction() {
    if (transformCommitTimer_) transformCommitTimer_->stop();
    transformPreviewActive_ = false;
    transformPreviewKind_.clear();
    transformPreviewNodeIds_.clear();
    if (curvePanel_) curvePanel_->hide();
    addNodeMode_ = false;
    boxSelecting_ = false;
    if (canvas_) canvas_->cancelBoxSelection();
    activeCurveEdge_ = -1;
    draggingCurveControl_ = -1;
    curveDragChanged_ = false;
    curveEditRow_ = -1;
    curveEditTemplate_ = jsonv2::JsonEdge();
    curveEditBase_ = jsonv2::JsonMapDocument();
    selectedNodeIds_.clear();
    curveFitNodeIds_.clear();
    virtualNodeOrder_.clear();
    if (groupRotateActive_) cancelGroupRotate();
    if (groupRotatePanel_) groupRotatePanel_->hide();
    if (markerPublisher_) markerPublisher_->clearGroupRotateCenter();
    if (layoutManager_ && layoutManager_->toolStationBtn()) {
        layoutManager_->toolStationBtn()->setChecked(false);
    }
    if (canvas_) {
        canvas_->setCurveControlModeActive(false);
        canvas_->setCurveControlDragActive(false);
    }
    if (markerPublisher_) {
        markerPublisher_->setSelectedNodes(QStringList());
        markerPublisher_->setCurveHiddenNodes(QStringList());
        markerPublisher_->setActiveCurveEdge(-1);
        markerPublisher_->setVirtualPath();
        markerPublisher_->setAvoidancePreview();
    }
}

bool JsonEditorWidget::isDirty() const { return workspace_.isDirty(); }
QString JsonEditorWidget::currentDirectory() const { return workspace_.currentDirectory(); }
std::optional<RenderSnapshot> JsonEditorWidget::savedSnapshot() const {
    if (!workspace_.hasSavedDocument()) return std::nullopt;
    RenderSnapshot snapshot;
    snapshot.protocol = QStringLiteral("JSON schema_v2");
    snapshot.directory = workspace_.currentDirectory();
    QMap<QString, RenderNode> nodesById;
    const jsonv2::JsonMapDocument& saved = workspace_.savedDocument();
    for (const jsonv2::JsonNode& object : saved.nodes) {
        RenderNode node;
        node.key = object.id;
        node.label = object.name.isEmpty() ? node.key : object.name;
        node.pose.position.x = object.position.x;
        node.pose.position.y = object.position.y;
        node.pose.position.z = object.position.z;
        node.pose.orientation.x = object.quaternion.x;
        node.pose.orientation.y = object.quaternion.y;
        node.pose.orientation.z = object.quaternion.z;
        node.pose.orientation.w = object.quaternion.w;
        node.floor = object.floor;
        nodesById[node.key] = node;
        snapshot.nodes.push_back(node);
    }
    int index = 0;
    for (const jsonv2::JsonEdge& object : saved.edges) {
        const QString fromId = object.from;
        const QString toId = object.to;
        if (!nodesById.contains(fromId) || !nodesById.contains(toId)) continue;
        const RenderNode from = nodesById.value(fromId);
        const RenderNode to = nodesById.value(toId);
        RenderEdge edge;
        edge.key = QStringLiteral("json_edge_%1").arg(index++);
        edge.floor = from.floor;
        edge.bidirectional = object.direction.toUpper() == QStringLiteral("BOTH");
        const QVector3D p0(from.pose.position.x, from.pose.position.y, from.pose.position.z);
        const QVector3D p3(to.pose.position.x, to.pose.position.y, to.pose.position.z);
        if (object.curve && object.curve->controlPoints.size() == 2) {
            const QVector3D p1(object.curve->controlPoints.at(0).x, object.curve->controlPoints.at(0).y,
                               object.curve->controlPoints.at(0).z);
            const QVector3D p2(object.curve->controlPoints.at(1).x, object.curve->controlPoints.at(1).y,
                               object.curve->controlPoints.at(1).z);
            for (int sample = 0; sample <= 30; ++sample) {
                const float t = static_cast<float>(sample) / 30.0f;
                const float u = 1.0f - t;
                edge.points.push_back(u*u*u*p0 + 3*u*u*t*p1 + 3*u*t*t*p2 + t*t*t*p3);
            }
        } else {
            edge.points = {p0, p3};
        }
        snapshot.edges.push_back(edge);
    }
    for (const jsonv2::JsonBinding& binding : saved.bindings) {
        const jsonv2::JsonGeometry* geometry = nullptr;
        RenderGeometryKind kind = RenderGeometryKind::Stock;
        QString label;
        if (const auto* stock = std::get_if<jsonv2::JsonStockBinding>(&binding.payload)) {
            if (!stock->geometry) continue;
            geometry = &*stock->geometry;
            label = stock->stockProperties.value(QStringLiteral("shelfName")).toString();
            if (label.isEmpty())
                label = stock->stockProperties.value(QStringLiteral("shelfCode")).toString();
        } else if (const auto* charge =
                       std::get_if<jsonv2::JsonChargeBinding>(&binding.payload)) {
            if (!charge->geometry) continue;
            geometry = &*charge->geometry;
            kind = RenderGeometryKind::Charge;
        } else {
            continue;
        }
        const auto nodeIt = nodesById.constFind(binding.pointId);
        if (nodeIt == nodesById.constEnd()) continue;
        const jsonv2::JsonNode* sourceNode = saved.node(binding.pointId);
        jsonv2::JsonGeometryWorldPose world;
        if (!sourceNode || !jsonv2::geometryWorldPose(*sourceNode, *geometry, &world)) continue;

        RenderGeometry rendered;
        rendered.key = QStringLiteral("json_geometry_%1_%2")
            .arg(binding.type.toLower(), binding.pointId);
        rendered.label = label.isEmpty()
            ? (binding.pointName.isEmpty() ? binding.pointId : binding.pointName) : label;
        rendered.pose.position.x = world.position.x;
        rendered.pose.position.y = world.position.y;
        rendered.pose.position.z = world.position.z;
        rendered.pose.orientation.x = world.orientation.x;
        rendered.pose.orientation.y = world.orientation.y;
        rendered.pose.orientation.z = world.orientation.z;
        rendered.pose.orientation.w = world.orientation.w;
        rendered.size = QVector3D(geometry->size.x, geometry->size.y, geometry->size.z);
        rendered.floor = nodeIt->floor;
        rendered.kind = kind;
        snapshot.geometries.push_back(rendered);
    }
    return snapshot;
}
void JsonEditorWidget::discardChanges() {
    if (curvePanel_ && curvePanel_->isVisible()) cancelCurveEditor();
    transformCommitTimer_->stop();
    transformPreviewActive_ = false;
    workspace_.discardChanges();
    resetMapInteraction();
}
void JsonEditorWidget::activateSession() {
    setEnabled(true);
    if (actions_) actions_->setActive(true);
    canvas_->setRenderingActive(true);
    updateFloorCombo();
    if (layoutManager_) layoutManager_->relayout();
    if (markerPublisher_) markerPublisher_->publish();
    refreshZoneHighlight();
    canvas_->forceRefresh();
}
void JsonEditorWidget::deactivateSession() {
    commitPendingNodeTransform();
    if (zoneFlashTimer_) zoneFlashTimer_->stop();
    if (markerPublisher_) markerPublisher_->clear();
    if (rulerHandler_ && rulerHandler_->isActive()) rulerHandler_->finish();
    if (actions_) actions_->setActive(false);
    canvas_->resetInteractionState();
    canvas_->setRenderingActive(false);
    // 先收起以本页为父控件的模态框，再禁用页面：禁用父控件会让正在 exec() 的
    // 模态框失效且无法退出，界面会彻底卡死。
    if (DialogPresenter::dismissModalsOwnedBy(this) && layoutManager_) {
        layoutManager_->logWidget()->log(ELogOperation::MAP_SAVE,
                                        QStringLiteral("界面切换"),
                                        QStringLiteral("关闭了仍挂在本页上的模态对话框"));
    }
    setEnabled(false);
}

void JsonEditorWidget::setPointCloudDisplayMode(PointCloudDisplayMode mode,
                                                bool importedDataAvailable) {
    if (canvas_) canvas_->setPointCloudDisplayMode(mode, importedDataAvailable);
}

QString JsonEditorWidget::selectDirectory(const QString& title) const {
    const QString start = lastDirectory_.isEmpty() ? QDir::homePath() : lastDirectory_;
    return DialogPresenter::existingDirectory(const_cast<JsonEditorWidget*>(this), title, start,
                                              QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
}

void JsonEditorWidget::newDocument() {
    if (curvePanel_ && curvePanel_->isVisible() && !commitCurveEditor()) return;
    commitPendingNodeTransform();
    if (!confirmReplaceDocument()) return;
    workspace_.newDocument();
    resetMapInteraction();
}

void JsonEditorWidget::openDirectory() {
    if (curvePanel_ && curvePanel_->isVisible() && !commitCurveEditor()) return;
    commitPendingNodeTransform();
    if (!confirmReplaceDocument()) return;
    const QString directory = selectDirectory(QStringLiteral("选择 JSON V2 地图目录"));
    if (directory.isEmpty()) return;
    QString error;
    if (!workspace_.loadDirectory(directory, &error)) {
        QMessageBox::warning(this, QStringLiteral("打开失败"), error);
        return;
    }
    lastDirectory_ = directory;
    resetMapInteraction();
    layoutManager_->logWidget()->log(ELogOperation::MAP_LOAD,
                                     QStringLiteral("加载 JSON schema_v2 地图"), directory);
    emit mapDirectoryChanged(directory);
}

bool JsonEditorWidget::confirmReplaceDocument() {
    if (!workspace_.isDirty()) return true;
    QMessageBox box(QMessageBox::Question, QStringLiteral("未保存的修改"),
                    QStringLiteral("当前 JSON V2 地图存在未保存修改。"),
                    QMessageBox::NoButton, this);
    QPushButton* save = box.addButton(QStringLiteral("保存"), QMessageBox::AcceptRole);
    QPushButton* discard = box.addButton(QStringLiteral("放弃"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    box.setDefaultButton(save);
    DialogPresenter::exec(&box, this);
    if (box.clickedButton() == save) return saveSession();
    if (box.clickedButton() == discard) return true;
    return false;
}

bool JsonEditorWidget::saveSession() {
    if (saveInProgress_) {
        if (layoutManager_) {
            layoutManager_->logWidget()->log(
                ELogOperation::MAP_SAVE, QStringLiteral("忽略重复的保存请求"),
                QStringLiteral("上一次保存尚未结束"));
        }
        return false;
    }
    saveInProgress_ = true;
    const bool saved = saveSessionInternal();
    saveInProgress_ = false;
    return saved;
}

bool JsonEditorWidget::saveSessionAs() {
    if (saveInProgress_) {
        if (layoutManager_) {
            layoutManager_->logWidget()->log(
                ELogOperation::MAP_SAVE, QStringLiteral("忽略重复的另存请求"),
                QStringLiteral("上一次保存尚未结束"));
        }
        return false;
    }
    saveInProgress_ = true;
    const bool saved = saveSessionAsInternal();
    saveInProgress_ = false;
    return saved;
}

bool JsonEditorWidget::ensureUniqueZoneNamesForSave() {
    const QVector<jsonv2::JsonZone>& zones = service_.document().zones;
    QSet<QString> seenNames;
    QVector<int> pendingIndexes;
    for (int i = 0; i < zones.size(); ++i) {
        const QString name = zones.at(i).name.trimmed();
        if (name.isEmpty() || seenNames.contains(name)) {
            pendingIndexes.push_back(i);
        } else {
            seenNames.insert(name);
        }
    }
    if (pendingIndexes.isEmpty()) return true;

    jsonv2::JsonMapDocument next = service_.document();
    for (int index : pendingIndexes) {
        const QString originalName = next.zones.at(index).name.trimmed();
        const QString zoneId = next.zones.at(index).id;
        while (true) {
            const bool duplicate = !originalName.isEmpty();
            bool ok = false;
            const QString input = QInputDialog::getText(
                this,
                duplicate ? QStringLiteral("区域名称重复") : QStringLiteral("区域名称为空"),
                duplicate
                    ? QStringLiteral("区域“%1”的名称为“%2”，与其他区域重复，请重新输入：")
                          .arg(zoneId, originalName)
                    : QStringLiteral("区域“%1”的名称为空，请重新输入：").arg(zoneId),
                QLineEdit::Normal, QString(), &ok).trimmed();
            if (!ok) return false;
            if (input.isEmpty()) {
                QMessageBox::information(this, QStringLiteral("区域名称为空"),
                                         QStringLiteral("请输入区域名称。"));
                continue;
            }
            bool nameExists = false;
            for (int j = 0; j < next.zones.size(); ++j) {
                if (j != index && next.zones.at(j).name.trimmed() == input) {
                    nameExists = true;
                    break;
                }
            }
            if (nameExists) {
                QMessageBox::warning(this, QStringLiteral("区域名称重复"),
                                     QStringLiteral("区域名称“%1”已存在，请重新输入。")
                                         .arg(input));
                continue;
            }
            next.zones[index].name = input;
            break;
        }
    }
    service_.applyDocument(next, QStringLiteral("修正区域名称"));
    return true;
}

bool JsonEditorWidget::saveSessionInternal() {
    if (curvePanel_ && curvePanel_->isVisible() && !commitCurveEditor()) return false;
    commitPendingNodeTransform();
    if (!ensureUniqueZoneNamesForSave()) return false;
    if (workspace_.currentDirectory().isEmpty()) return saveSessionAsInternal();
    QString error;
    if (!workspace_.save(&error)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"), error);
        return false;
    }
    layoutManager_->logWidget()->log(ELogOperation::MAP_SAVE,
                                     QStringLiteral("保存 JSON schema_v2 地图"),
                                     workspace_.currentDirectory());
    return true;
}

bool JsonEditorWidget::saveSessionAsInternal() {
    if (curvePanel_ && curvePanel_->isVisible() && !commitCurveEditor()) return false;
    commitPendingNodeTransform();
    if (!ensureUniqueZoneNamesForSave()) return false;
    const QString directory = selectDirectory(QStringLiteral("选择 JSON V2 保存目录"));
    if (directory.isEmpty()) return false;
    QString error;
    if (!workspace_.saveAs(directory, &error)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"), error);
        return false;
    }
    layoutManager_->logWidget()->log(ELogOperation::MAP_SAVE,
                                     QStringLiteral("另存 JSON schema_v2 地图"), directory);
    return true;
}

SaveResult JsonEditorWidget::save() {
    return saveSession() ? SaveResult::Success : SaveResult::CancelledOrFailed;
}

SaveResult JsonEditorWidget::saveAs() {
    return saveSessionAs() ? SaveResult::Success : SaveResult::CancelledOrFailed;
}

void JsonEditorWidget::saveDocument() { saveSession(); }
void JsonEditorWidget::saveDocumentAs() { saveSessionAs(); }

void JsonEditorWidget::reloadFromWorkspace() {
    updateFloorCombo();
    const bool writable = workspace_.hasDocument();
    if (layoutManager_) {
        layoutManager_->toolStationBtn()->setEnabled(writable);
        layoutManager_->toolRouteBtn()->setEnabled(writable);
        layoutManager_->toolCurvePathBtn()->setEnabled(writable);
        if (layoutManager_->toolAlignBtn()) {
            layoutManager_->toolAlignBtn()->setEnabled(writable);
        }
    }
}

}  // namespace forklift_nav
